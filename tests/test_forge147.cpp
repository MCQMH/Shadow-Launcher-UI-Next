// Forge 旧版安装集成测试（Legacy 2 路线验证；Legacy 3 已随 1.5.2- 屏蔽移除）
// 用法: Forge147Test <mcVersion> <forgeVersion> [gameDir]
// 依赖库独立测速/验收: Forge147Test --prefetch <mcVersion> <forgeVersion> <installer.jar> <gameDir> [fallbackDir] [contentCacheDir]
#include <QCoreApplication>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QDebug>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <cstdio>

#include "core/mod_loader_installer.h"
#include "utils/logger.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == QStringLiteral("--prefetch")) {
        const QStringList args = app.arguments();
        if (args.size() < 6) return 2;
        // 此模式使用独立目录直连，测试数据与日常启动器设置隔离。
        app.setOrganizationName(QStringLiteral("ShadowLauncherTests"));
        QNetworkProxyFactory::setUseSystemConfiguration(false);
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
        QFile installer(args[4]);
        if (!installer.open(QIODevice::ReadOnly)) return 2;
        const QByteArray data = installer.readAll();
        installer.close();
        const QString gameDir = QDir(args[5]).absolutePath();
        if (!QDir().mkpath(gameDir)) return 2;
        ShadowLauncher::installFileLogger(gameDir);
        ShadowLauncher::ModLoaderInstaller ml(&app);
        ml.setGameDir(gameDir);
        ml.setLibraryCacheDirs(args.value(6), args.value(7));
        QElapsedTimer timer;
        bool failed = false;
        int done = 0, total = 0;
        QObject::connect(&ml, &ShadowLauncher::ModLoaderInstaller::installerLibsStarted, &app,
            [&timer]() { timer.start(); });
        QObject::connect(&ml, &ShadowLauncher::ModLoaderInstaller::installerLibsFileProgress, &app,
            [&done, &total](int completed, int count) { done = completed; total = count; });
        QObject::connect(&ml, &ShadowLauncher::ModLoaderInstaller::installerLibsFailed, &app,
            [&failed](const QString& error) { failed = true; qWarning().noquote() << error; });
        QObject::connect(&ml, &ShadowLauncher::ModLoaderInstaller::installerLibsDone, &app,
            [&]() {
                fprintf(stderr, "=== PREFETCH files=%d/%d elapsed=%lldms ok=%d ===\n", done, total,
                        static_cast<long long>(timer.elapsed()), failed ? 0 : 1);
                app.exit(!failed && done == total && total > 0 ? 0 : 1);
            });
        QObject::connect(&ml, &ShadowLauncher::ModLoaderInstaller::finished, &app,
            [&app](bool, const QString& error) { qWarning().noquote() << error; app.exit(1); });
        QTimer::singleShot(180000, &app, [&]() { ml.cancel(); app.exit(2); });
        QTimer::singleShot(0, &app, [&]() { ml.installForgeFromData(data, args[2], args[3], QStringLiteral("prefetch-test")); });
        return app.exec();
    }
    ShadowLauncher::installFileLogger(QCoreApplication::applicationDirPath());

    const QString mc = argc > 1 ? QString::fromUtf8(argv[1]) : QStringLiteral("1.5.2");
    const QString fv = argc > 2 ? QString::fromUtf8(argv[2]) : QStringLiteral("7.8.1.738");
    const QString gameDir = argc > 3 ? QString::fromUtf8(argv[3]) : QStringLiteral("forge_old_test_dir");
    QDir().mkpath(gameDir);

    auto* ml = new ShadowLauncher::ModLoaderInstaller(&app);
    ml->setGameDir(gameDir);

    QObject::connect(ml, &ShadowLauncher::ModLoaderInstaller::finished,
        [ml](bool ok, const QString& err) {
            fprintf(stderr, "=== FINISHED ok=%d err=%s\n", ok ? 1 : 0, err.toUtf8().constData());
            ml->deleteLater();
            QCoreApplication::exit(ok ? 0 : 1);
        });
    QObject::connect(ml, &ShadowLauncher::ModLoaderInstaller::logMessage,
        [](const QString& msg) {
            fprintf(stderr, "[ML] %s\n", msg.toUtf8().constData());
        });
    QObject::connect(ml, &ShadowLauncher::ModLoaderInstaller::installerLibsFileProgress,
        [](int done, int total) {
            fprintf(stderr, "[ML] libsProgress %d/%d\n", done, total);
        });
    QObject::connect(ml, &ShadowLauncher::ModLoaderInstaller::progressChanged,
        [](int step, int total, const QString& status) {
            fprintf(stderr, "[ML] progress %d/%d %s\n", step, total, status.toUtf8().constData());
        });
    QObject::connect(ml, &ShadowLauncher::ModLoaderInstaller::waitingForMC,
        [ml]() {
            fprintf(stderr, "[ML] waitingForMC → forgeContinueInstall\n");
            ml->forgeContinueInstall();
        });

    fprintf(stderr, "=== START installForge mc=%s fv=%s gameDir=%s\n",
           mc.toUtf8().constData(), fv.toUtf8().constData(), gameDir.toUtf8().constData());
    ml->installForge(mc, fv, mc + QStringLiteral("-forge-") + fv, QString());

    QTimer::singleShot(180000, []() {
        fprintf(stderr, "=== TIMEOUT 180s\n");
        QCoreApplication::exit(2);
    });

    return app.exec();
}
