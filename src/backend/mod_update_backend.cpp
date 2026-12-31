// SPDX-License-Identifier: AGPL-3.0-or-later
#include "mod_update_backend.h"
#include <QDir>
#include <QFutureWatcher>
#include <QSet>
#include <QtConcurrentRun>

namespace ShadowLauncher {

ModUpdateBackend::ModUpdateBackend(Resolve resolve, std::function<QString()> cfKey, QObject* parent)
    : QObject(parent), m_resolve(std::move(resolve)), m_cfKey(std::move(cfKey)) {}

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

QVariantList ModUpdateBackend::items() const
{
    QVariantList rows;
    for (const auto& c : m_items)
        rows.append(QVariantMap{{"file", c.file}, {"current", c.current}, {"target", c.target},
                                {"source", c.source}, {"targetFile", c.targetFile}});
    return rows;
}

void ModUpdateBackend::check(const QString& id)
{
    if (busy()) return;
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
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_summary = tr("正在下载并校验 %1 个 Mod…").arg(selected.size());
    emit changed();
    auto* watcher = new QFutureWatcher<ModUpdates::Batch>(this);
    connect(watcher, &QFutureWatcher<ModUpdates::Batch>::finished, this, [this, watcher] {
        const auto batch = watcher->result();
        watcher->deleteLater();
        if (*m_cancel) return finish(tr("已取消，未修改 Mod"));
        if (!batch.error.isEmpty()) return finish(batch.error);
        const auto now = m_resolve(m_id);
        if (!stillValid(now)) return finish(tr("实例已变化或游戏正在运行，请关闭游戏后重新检查"));
        const auto error = ModUpdates::commit(now, batch);
        m_items.clear();
        emit filesChanged(m_id);
        finish(error.isEmpty() ? tr("已更新 %1 个 Mod，旧文件已备份").arg(batch.selected.size()) : error);
    });
    watcher->setFuture(QtConcurrent::run([ctx = m_ctx, selected, cancel = m_cancel] {
        return ModUpdates::prepare(ctx, selected, ModUpdates::network({}, cancel), cancel);
    }));
}

} // namespace ShadowLauncher
