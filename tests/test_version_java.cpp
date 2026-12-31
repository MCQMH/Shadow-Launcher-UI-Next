// SPDX-License-Identifier: AGPL-3.0-or-later
#include "backend/settings_backend.h"
#include "core/version_java.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <cstdio>
#include <thread>

using namespace ShadowLauncher;

int main(int argc, char** argv)
{
    // 将本测试自身复制到临时运行时目录。模拟 -version，不依赖宿主机安装任何 Java。
    if (argc == 2 && QByteArray(argv[1]) == "-version") {
        const QString bin = QFileInfo(QString::fromLocal8Bit(argv[0])).absolutePath();
        if (bin.contains("cancel-slow") || bin.contains("cancel-later")) {
            QFile marker(bin + "/started");
            if (marker.open(QIODevice::WriteOnly)) marker.close();
            if (bin.contains("cancel-slow")) QThread::msleep(10000);
        }
        std::fprintf(stderr, "openjdk version \"17.0.9\"\nOpenJDK 64-Bit Server VM\n");
        return 0;
    }
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid()) return 2;
    app.setOrganizationName("ShadowVersionJavaTest");
    app.setApplicationName(QUuid::createUuid().toString(QUuid::Id128));
    QSettings store(app.organizationName(), app.applicationName());
    SettingsBackend settings;
    settings.setMinecraftDir(dir.path());
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        if (!ok) { ++failures; std::fprintf(stderr, "FAIL %s\n", label); }
    };
    auto runtime = [&](const QString& rel, const QByteArray& version, bool windowed = false) {
        const QString home = dir.filePath("versions/Pack/" + rel);
        QDir().mkpath(home + "/bin/server");
        const QString path = home + (windowed ? "/bin/javaw.exe" : "/bin/java.exe");
        check(QFile::copy(app.applicationFilePath(), path), "copy test executable");
        QFile jvm(home + "/bin/server/jvm.dll");
        check(jvm.open(QIODevice::WriteOnly), "create JVM marker");
        QFile release(home + "/release");
        check(release.open(QIODevice::WriteOnly), "create release");
        release.write("JAVA_VERSION=\"" + version + "\"\n");
        return path;
    };
    const auto newer = runtime("java/21", "21.0.1");
    const auto exact = runtime("game/runtime/java-runtime-gamma/windows-x64/jdk", "17.0.9", true);
    const auto legacy = runtime(".minecraft/jre8", "1.8.0_421");
    runtime("saves/World/java", "17.0.9");
    auto plan = [&](int required) { return settings.versionJavaPlan("Pack", required); };
    check(plan(17).preferred == QStringList{exact, newer}, "exact first, ignore saves");
    check(plan(8).preferred == QStringList{legacy}, "Java 8 exact");
    check(plan(25).preferred.isEmpty(), "too old");
    check(!VersionJava::compatible(25, 17), "Java 17 compatibility ceiling");
    QString reason;
    check(SettingsBackend::probeVersionJava({newer}, 21, &reason).isEmpty() && reason.contains("17"),
          "explain actual incompatible Java version");
    check(SettingsBackend::probeVersionJava({exact}, 17) == exact, "actual version probe");
    check(settings.setVersionJavaChoice("Pack", 2, newer), "manual choice");
    check(plan(17).preferred == QStringList{newer}, "manual before automatic");
    check(plan(8).preferred.isEmpty() && plan(8).reason.contains("21"), "explain incompatible choice");
    check(settings.javaPath().isEmpty() && settings.versionJavaMode("Other") == 0, "isolated settings");
    QTemporaryDir other;
    check(other.isValid(), "second game root");
    settings.setMinecraftDir(other.path());
    check(settings.versionJavaMode("Pack") == 0 && plan(17).selected.isEmpty(),
          "same version id in different game root starts in automatic mode");
    const QString otherJava = other.filePath("versions/Pack/java.exe");
    QDir().mkpath(QFileInfo(otherJava).absolutePath());
    check(QFile::copy(app.applicationFilePath(), otherJava), "second root Java");
    check(settings.setVersionJavaChoice("Pack", 2, otherJava) && plan(17).selected == otherJava,
          "second root has its own choice");
    settings.setMinecraftDir(dir.path());
    check(settings.versionJavaMode("Pack") == 2 && plan(17).selected == newer,
          "restore first root choice");
    settings.setMinecraftDir(other.path());
    check(settings.versionJavaMode("Pack") == 2 && plan(17).selected == otherJava,
          "restore second root choice");
    settings.setMinecraftDir(dir.path());
    check(settings.versionJavaPlan("../Pack", 17).preferred.isEmpty(), "reject traversal");
    check(QFile::remove(newer) && plan(17).preferred.isEmpty(), "missing manual path falls through");
    check(plan(17).reason.contains("不存在"), "explain missing Java");
    check(settings.setVersionJavaChoice("Pack", 3, {}) && plan(17).preferred.isEmpty(), "follow global");
    check(settings.setVersionJavaChoice("Pack", 0, {}) && plan(17).preferred == QStringList{exact},
          "restore automatic");

    const auto slow = runtime("cancel-slow", "17.0.9");
    const auto later = runtime("cancel-later", "17.0.9");
    const QString slowMarker = QFileInfo(slow).absolutePath() + "/started";
    const QString laterMarker = QFileInfo(later).absolutePath() + "/started";
    std::atomic_bool cancelled = false;
    std::thread cancelThread([&] {
        QElapsedTimer timer;
        timer.start();
        while (!QFileInfo::exists(slowMarker) && timer.elapsed() < 4000)
            QThread::msleep(10);
        cancelled.store(true);
    });
    QElapsedTimer probeTimer;
    probeTimer.start();
    const QString cancelledResult = SettingsBackend::probeVersionJava({slow, later}, 17, nullptr, &cancelled);
    cancelThread.join();
    check(QFileInfo::exists(slowMarker), "first candidate actually started");
    check(cancelledResult.isEmpty() && probeTimer.elapsed() < 6000, "cancel active Java probe promptly");
    check(!QFileInfo::exists(laterMarker), "cancel prevents execution of subsequent candidate");
    store.clear();
    store.sync();
    std::fprintf(stderr, "VersionJavaTest failures=%d\n", failures);
    return failures ? 1 : 0;
}
