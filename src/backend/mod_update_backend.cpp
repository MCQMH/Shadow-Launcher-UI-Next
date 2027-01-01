// SPDX-License-Identifier: AGPL-3.0-or-later
#include "mod_update_backend.h"
#include <QDir>
#include <QFutureWatcher>
#include <QMutexLocker>
#include <QSet>
#include <QtConcurrentRun>

namespace ShadowLauncher {

ModUpdateBackend::ModUpdateBackend(Resolve resolve, std::function<QString()> cfKey, QObject* parent)
    : QObject(parent), m_resolve(std::move(resolve)), m_cfKey(std::move(cfKey))
{
    m_progressTimer.setInterval(150);
    connect(&m_progressTimer, &QTimer::timeout, this, &ModUpdateBackend::syncDownloadProgress);
}

ModUpdateBackend::~ModUpdateBackend() { cancel(); }

void ModUpdateBackend::cancel()
{
    if (m_cancel) *m_cancel = true;
}

void ModUpdateBackend::finish(const QString& message)
{
    m_cancel.reset();
    m_summary = message;
    emit changed();
}

bool ModUpdateBackend::stillValid(const ModUpdates::Context& now) const
{
    return now.dir == m_ctx.dir && now.loader == m_ctx.loader && now.mc == m_ctx.mc
        && now.shared == m_ctx.shared && !now.inUse;
}

QString ModUpdateBackend::scope() const
{
    if (m_ctx.mc.isEmpty() || m_ctx.loader.isEmpty()) return {};
    return m_ctx.mc + " · " + m_ctx.loader + " · "
        + (m_ctx.shared ? tr("共享目录，更新会影响其他共用实例") : tr("当前实例"));
}

namespace {
QVariantList candidateRows(const QList<ModUpdates::Candidate>& candidates)
{
    QVariantList rows;
    for (const auto& c : candidates)
        rows.append(QVariantMap{{"file", c.file}, {"current", c.current}, {"target", c.target},
                                {"source", c.source}, {"targetFile", c.targetFile}, {"size", c.size}});
    return rows;
}
}

QVariantList ModUpdateBackend::items() const { return candidateRows(m_items); }
QVariantList ModUpdateBackend::downloadItems() const { return candidateRows(m_downloadItems); }

QVariantList ModUpdateBackend::downloadProgress() const
{
    using Stage = ModUpdates::TransferStage;
    QVariantList rows;
    for (const auto& progress : m_downloadProgress) {
        QString status;
        switch (progress.stage) {
        case Stage::Waiting: status = tr("等待下载"); break;
        case Stage::Downloading: status = tr("下载中"); break;
        case Stage::Verifying: status = tr("校验中"); break;
        case Stage::Ready: status = tr("已校验，等待替换"); break;
        case Stage::Installed: status = tr("已更新"); break;
        case Stage::Cancelled: status = tr("已取消"); break;
        case Stage::Failed: status = tr("更新未完成"); break;
        }
        rows.append(QVariantMap{{"received", progress.received}, {"speed", progress.speed},
                                {"status", status}, {"installed", progress.stage == Stage::Installed}});
    }
    return rows;
}

qint64 ModUpdateBackend::downloadReceived() const
{
    qint64 received = 0;
    for (const auto& progress : m_downloadProgress) received += progress.received;
    return received;
}

qint64 ModUpdateBackend::downloadTotal() const
{
    qint64 total = 0;
    for (const auto& item : m_downloadItems) total += item.size;
    return total;
}

qint64 ModUpdateBackend::downloadSpeed() const
{
    qint64 speed = 0;
    for (const auto& progress : m_downloadProgress) speed += progress.speed;
    return speed;
}

void ModUpdateBackend::clearDownloadProgress()
{
    if (busy() || m_downloadItems.isEmpty()) return;
    m_downloadItems.clear();
    m_downloadProgress.clear();
    emit downloadItemsChanged();
    emit progressChanged();
}

void ModUpdateBackend::syncDownloadProgress()
{
    if (!m_downloadState) return;
    QList<ModUpdates::TransferProgress> snapshot;
    {
        const QMutexLocker lock(&m_downloadState->mutex);
        snapshot = m_downloadState->progress;
    }
    if (m_downloadProgress == snapshot) return;
    m_downloadProgress = snapshot;
    emit progressChanged();
    if (downloadReceived() == downloadTotal() && downloadSpeed() == 0) {
        const QString summary = tr("下载完成，正在校验并准备替换 Mod…");
        if (m_summary != summary) {
            m_summary = summary;
            emit changed();
        }
    }
}

void ModUpdateBackend::finishDownload(const QString& message, ModUpdates::TransferStage stage)
{
    m_progressTimer.stop();
    syncDownloadProgress();
    m_downloadState.reset();
    for (auto& progress : m_downloadProgress) {
        progress.speed = 0;
        progress.stage = stage;
    }
    emit progressChanged();
    finish(message);
}

void ModUpdateBackend::check(const QString& id)
{
    if (busy()) return;
    clearDownloadProgress();
    m_id = id;
    m_items.clear();
    m_ctx = m_resolve(id);
    if (m_ctx.dir.isEmpty() || m_ctx.mc.isEmpty() || !m_ctx.cfLoader)
        return finish(tr("无法确定游戏版本或加载器，请刷新版本列表后重试"));
    if (!QDir(m_ctx.dir).exists()) return finish(tr("当前实例没有可检查的 Mod"));
    const QString key = m_cfKey();
    m_summary = tr("正在按游戏版本和加载器检查更新…");
    m_cancel = std::make_shared<std::atomic_bool>(false);
    emit changed();
    auto* watcher = new QFutureWatcher<ModUpdates::Scan>(this);
    connect(watcher, &QFutureWatcher<ModUpdates::Scan>::finished, this, [this, watcher, cf = !key.isEmpty()] {
        const auto result = watcher->result();
        watcher->deleteLater();
        if (*m_cancel) return finish(tr("已取消，未修改 Mod"));
        m_items = result.updates;
        QString text = tr("共 %1 个，找到 %2 个正式版更新，%3 个未识别")
            .arg(result.total).arg(m_items.size()).arg(result.unknown);
        if (result.incomplete) text += tr("。部分查询失败，请重试");
        else if (!cf) text += tr("。仅检查了 Modrinth");
        finish(text);
    });
    watcher->setFuture(QtConcurrent::run([ctx = m_ctx, key, cancel = m_cancel] {
        return ModUpdates::check(ctx, ModUpdates::network(key, cancel), !key.isEmpty(), cancel);
    }));
}

void ModUpdateBackend::apply(const QString& id, const QVariantList& indices)
{
    if (busy() || id != m_id || indices.isEmpty()) return;
    if (!stillValid(m_resolve(id))) return finish(tr("实例已变化或游戏正在运行，请关闭游戏后重新检查"));
    QList<ModUpdates::Candidate> selected;
    QSet<int> seen;
    for (const auto& item : indices) {
        bool ok = false;
        const auto i = item.toInt(&ok);
        if (!ok || i < 0 || i >= m_items.size() || seen.contains(i)) return;
        seen.insert(i);
        selected.append(m_items.at(i));
    }
    m_downloadItems = selected;
    m_downloadProgress = QList<ModUpdates::TransferProgress>(selected.size());
    m_downloadState = std::make_shared<DownloadState>();
    m_downloadState->progress = m_downloadProgress;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_summary = tr("正在下载并校验 %1 个 Mod…").arg(selected.size());
    emit downloadItemsChanged();
    emit progressChanged();
    emit changed();
    m_progressTimer.start();
    auto* watcher = new QFutureWatcher<ModUpdates::Batch>(this);
    connect(watcher, &QFutureWatcher<ModUpdates::Batch>::finished, this, [this, watcher] {
        const auto batch = watcher->result();
        watcher->deleteLater();
        using Stage = ModUpdates::TransferStage;
        if (*m_cancel) return finishDownload(tr("已取消，未修改 Mod"), Stage::Cancelled);
        if (!batch.error.isEmpty()) return finishDownload(batch.error, Stage::Failed);
        const auto now = m_resolve(m_id);
        if (!stillValid(now))
            return finishDownload(tr("实例已变化或游戏正在运行，请关闭游戏后重新检查"), Stage::Failed);
        syncDownloadProgress();
        const auto error = ModUpdates::commit(now, batch);
        m_items.clear();
        emit filesChanged(m_id);
        finishDownload(error.isEmpty() ? tr("已更新 %1 个 Mod，旧文件已备份").arg(batch.selected.size()) : error,
                       error.isEmpty() ? Stage::Installed : Stage::Failed);
    });
    watcher->setFuture(QtConcurrent::run([ctx = m_ctx, selected, cancel = m_cancel, state = m_downloadState] {
        const auto observe = [state](qsizetype index, const ModUpdates::TransferProgress& progress) {
            const QMutexLocker lock(&state->mutex);
            state->progress[index] = progress;
        };
        return ModUpdates::prepare(ctx, selected, ModUpdates::network({}, cancel), cancel, observe);
    }));
}

} // namespace ShadowLauncher
