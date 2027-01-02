// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QDateTime>
#include <QTemporaryDir>
#include <QUrl>
#include <atomic>
#include <functional>
#include <memory>

namespace ShadowLauncher::ModUpdates {

struct Context {
    QString dir, mc, loader;
    int cfLoader = 0;
    bool shared = false;
    bool inUse = false;
};

struct Candidate {
    QString file, current, target, source, targetFile;
    QByteArray originalSha1, targetSha1;
    QUrl url;
    QStringList sources;
    qint64 size = 0;
};

struct Scan {
    QList<Candidate> updates;
    int total = 0, unknown = 0;
    bool incomplete = false;
};

using Cancel = std::shared_ptr<std::atomic_bool>;
using FetchProgress = std::function<void(qint64 received, qint64 bytesPerSecond)>;
using Fetch = std::function<QByteArray(const QUrl&, const QByteArray& body, qint64 limit,
                                      const FetchProgress& progress)>;

enum class TransferStage { Waiting, Downloading, Verifying, Ready, Installed, Cancelled, Failed };

struct TransferProgress {
    qint64 received = 0;
    qint64 speed = 0;
    TransferStage stage = TransferStage::Waiting;

    bool operator==(const TransferProgress& other) const
    {
        return received == other.received && speed == other.speed && stage == other.stage;
    }
};

using TransferObserver = std::function<void(qsizetype index, const TransferProgress& progress)>;
struct DownloadFile {
    QString path;
    QStringList sources;
    qint64 size;
    QByteArray sha1;
};
using Download = std::function<void(const QList<DownloadFile>&, Cancel, const TransferObserver&)>;
Download downloader(const QString& cfKey);
Fetch network(const QString& cfKey, Cancel cancel);
Scan check(const Context& ctx, const Fetch& fetch, bool useCurseForge, Cancel cancel);

struct Batch {
    std::shared_ptr<QTemporaryDir> staging;
    QList<Candidate> selected;
    QList<QDateTime> modified;
    QString error;
};
Batch prepare(const Context& ctx, const QList<Candidate>& selected,
              const Download& download, Cancel cancel, const TransferObserver& observer = {});
// 在主线程重新核对实例与游戏状态之后才调用。只做文件状态检查和同卷改名。
QString commit(const Context& ctx, const Batch& batch);

} // namespace ShadowLauncher::ModUpdates
