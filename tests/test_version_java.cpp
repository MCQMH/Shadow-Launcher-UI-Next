// SPDX-License-Identifier: AGPL-3.0-or-later
#include "backend/settings_backend.h"
#include "core/version_java.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUuid>
#include <cstdio>

using namespace ShadowLauncher;

int main(int argc, char** argv)
{
    // 将本测试自身复制到临时运行时目录。模拟 -version，不依赖宿主机安装任何 Java。
    if (argc == 2 && QByteArray(argv[1]) == "-version") {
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
    check(settings.versionJavaPlan("../Pack", 17).preferred.isEmpty(), "reject traversal");
    check(QFile::remove(newer) && plan(17).preferred.isEmpty(), "missing manual path falls through");
    check(plan(17).reason.contains("不存在"), "explain missing Java");
    check(settings.setVersionJavaChoice("Pack", 3, {}) && plan(17).preferred.isEmpty(), "follow global");
    check(settings.setVersionJavaChoice("Pack", 0, {}) && plan(17).preferred == QStringList{exact},
          "restore automatic");
    store.clear();
    store.sync();
    std::fprintf(stderr, "VersionJavaTest failures=%d\n", failures);
    return failures ? 1 : 0;
}
