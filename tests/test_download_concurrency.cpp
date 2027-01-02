// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
// 回归：MC 本体下载并发不能再被硬夹回 24。
// v2.0.1 曾把设置、引擎、滑块统一夹到 24，冷装 5464 个资源文件从 ~18s 退化到 ~77s。
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QThread>
#include <QTemporaryDir>
#include <cstdio>

#include "core/version_downloader.h"
#include "utils/content_cache.h"
#include "utils/hash_utils.h"

using namespace ShadowLauncher;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    int fail = 0;
    auto check = [&fail](bool ok, const char* name) {
        std::printf("  [%s] %s\n", ok ? "OK" : "FAIL", name);
        if (!ok) ++fail;
    };

    const int def = defaultDownloadConcurrency();
    check(def >= 64 && def <= 192, "default concurrency is auto 64..192");
    check(kMaxDownloadConcurrency == 256, "hard ceiling is 256");

    VersionDownloader dl;
    DownloadConfig cfg;
    cfg.maxWorkers = 192;
    dl.setDownloadConfig(cfg);
    check(dl.maxWorkers() == 192, "configured 192 reaches the engine unchanged");

    cfg.maxWorkers = 24;
    dl.setDownloadConfig(cfg);
    check(dl.maxWorkers() == 24, "explicit lower value 24 is still honoured");

    cfg.maxWorkers = 999;
    dl.setDownloadConfig(cfg);
    check(dl.maxWorkers() == kMaxDownloadConcurrency, "oversized value clamps to 256");

    cfg.maxWorkers = 0;
    dl.setDownloadConfig(cfg);
    check(dl.maxWorkers() == 1, "non-positive value clamps to 1");

    // 共享内容缓存：写入后能在另一个目录还原同一份内容
    QTemporaryDir td;
    check(td.isValid(), "temp dir for content-cache test");
    if (td.isValid()) {
        const QByteArray payload = QByteArrayLiteral("shadow content cache payload 0123456789");
        const QString src = td.path() + QStringLiteral("/src.bin");
        const QString dst = td.path() + QStringLiteral("/restored/out.bin");
        QFile sf(src);
        if (sf.open(QIODevice::WriteOnly)) { sf.write(payload); sf.close(); }
        const QString sha1 = sha1Hex(payload);
        const QString root = td.path() + QStringLiteral("/cache/SHA-1");
        ContentCache::store(root, sha1, src);
        check(QFileInfo::exists(ContentCache::filePath(root, sha1)), "content cache stores by SHA-1");
        check(ContentCache::restoreTo(root, sha1, payload.size(), dst), "content cache restores to another dir");
        QFile df(dst);
        QByteArray got;
        if (df.open(QIODevice::ReadOnly)) { got = df.readAll(); df.close(); }
        check(got == payload, "restored content matches original");

        // 预置核心 JAR，走公开下载入口的真实校验流程，无需网络。
        const QString verifyId = QStringLiteral("verify-fixture");
        const QString versionDir = td.filePath(QStringLiteral("versions/") + verifyId);
        QDir().mkpath(versionDir);
        QFile jar(versionDir + QLatin1Char('/') + verifyId + QStringLiteral(".jar"));
        const bool fixtureReady = jar.open(QIODevice::WriteOnly) && jar.write(payload) == payload.size();
        jar.close();
        check(fixtureReady, "verify lifecycle fixture");
        if (fixtureReady) {
            const QJsonObject manifest{{QStringLiteral("downloads"), QJsonObject{
                {QStringLiteral("client"), QJsonObject{
                    {QStringLiteral("sha1"), sha1}, {QStringLiteral("size"), payload.size()}}}}}};

            auto pumpUntil = [](const std::function<bool()>& finished, int timeoutMs) {
                QElapsedTimer timer;
                timer.start();
                while (!finished() && timer.elapsed() < timeoutMs) {
                    QCoreApplication::processEvents();
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                    QThread::msleep(1);
                }
                return finished();
            };

            VersionDownloader verifier;
            verifier.setMinecraftDir(td.path());
            int finishes = 0;
            bool success = false;
            QObject::connect(&verifier, &VersionDownloader::downloadFinished, &app,
                             [&](bool ok, const QString&) { ++finishes; success = ok; });
            verifier.downloadVersion(manifest, verifyId);
            check(pumpUntil([&] { return finishes == 1; }, 5000) && success,
                  "normal verification emits one successful terminal result");

            // 在线程创建后的返回点连按取消，终态只能发一次。
            verifier.downloadVersion(manifest, verifyId);
            verifier.downloadVersion(manifest, verifyId);
            verifier.cancel();
            verifier.cancel();
            check(pumpUntil([&] { return finishes == 2; }, 5000) && !success,
                  "cancel during worker verification emits one failed terminal result");

            // 清单收集阶段会先报告进度；此时还未创建 worker。
            const auto duringCollection = QObject::connect(&verifier, &VersionDownloader::verifyProgressChanged,
                &app, [&](int, int) {
                    if (verifier.stateStr() == QStringLiteral("verifying")) {
                        verifier.cancel();
                        verifier.cancel();
                    }
                });
            verifier.downloadVersion(manifest, verifyId);
            check(pumpUntil([&] { return finishes == 3; }, 5000) && !success,
                  "cancel before worker creation emits one failed terminal result");
            QObject::disconnect(duringCollection);

            verifier.downloadVersion(manifest, verifyId);
            check(pumpUntil([&] { return finishes == 4; }, 5000) && success,
                  "verification can restart after cancellation");

            // 释放下载器时 worker 的结果可能尚未送达主线程，线程应自行收尾。
            for (int i = 0; i < 12; ++i) {
                auto* owner = new VersionDownloader;
                owner->setMinecraftDir(td.path());
                owner->downloadVersion(manifest, verifyId);
                delete owner;
            }
            pumpUntil([] { return false; }, 250);
            check(finishes == 4, "destroying verification owners allows safe asynchronous cleanup");
        }
    }

    std::printf("\n%s (%d FAIL)\n", fail == 0 ? "PASS" : "FAIL", fail);
    return fail == 0 ? 0 : 1;
}
