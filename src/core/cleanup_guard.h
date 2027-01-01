// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
#pragma once

// ── 清理/守卫的纯逻辑（可自检）──
// 抽出来的目的：这两段逻辑后果分别是"误删整版"和"磁盘残留"，不该只靠真机时序验证。

#include <QString>
#include <QStringList>
#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QUuid>
#include <QThreadPool>
#include <functional>

namespace ShadowLauncher {
namespace CleanupGuard {

/// 版本目录里是否存在用户存档。三种布局都要认：
///   versions/<id>/saves            （标准）
///   versions/<id>/game/saves       （版本隔离）
///   <gameDir>/saves                （共享根）
/// 命中任一即视为"玩过"，取消清理必须跳过删除。
inline bool dirHasUserSaves(const QString& versionDir, const QString& gameDir)
{
    const QStringList candidates = {
        versionDir + QStringLiteral("/saves"),
        versionDir + QStringLiteral("/game/saves"),
        gameDir + QStringLiteral("/saves"),
    };
    for (const QString& p : candidates) {
        if (!p.isEmpty() && QDir(p).exists()) return true;
    }
    return false;
}

/// 删除资源索引输家留下的 <fileName>.part.* 分片（镜像先赢时官方分片永远不会被回调清理）。
/// 返回删除的文件数。
inline int removeStaleIndexParts(const QString& dir, const QString& fileName)
{
    if (dir.isEmpty() || fileName.isEmpty()) return 0;
    QDir d(dir);
    if (!d.exists()) return 0;
    const QStringList stale = d.entryList({ fileName + QStringLiteral(".part.*") }, QDir::Files);
    int removed = 0;
    for (const QString& f : stale) {
        if (QFile::remove(d.absoluteFilePath(f))) ++removed;
    }
    return removed;
}

// MCQMH: 阻塞式递归删除目录（不再改名）。调用方应在工作线程里使用。
inline bool deleteDirRecursiveBlocking(const QString& dir)
{
    if (dir.isEmpty() || !QDir(dir).exists()) return true;
    return QDir(dir).removeRecursively();
}

// MCQMH: 调用方（通常是 UI 线程）同步尝试把目录改名到 .shadow-trash-*，
// 立即释放原路径，避免取消后马上重装同版本时新旧文件并发写同一目录。
// 改名成功返回 trash 路径；改名失败（文件被占用）返回原路径，由后台尽力删除；
// 目录不存在或为空返回空串。
// ⚠ 改名后的名字不再带原目录名：版本列表是靠 versions/<dir> 里有没有 json 认版本的
// （shadow_backend 扫描 → findVersionJson），若叫 "1.21.4.shadow-trash-xxx"，
// 那个 json 还在，列表里就会蹦出一个假版本。改成同级隐藏名后扫不到 json，自然被跳过。
inline QString detachDirForDelete(const QString& dir)
{
    if (dir.isEmpty() || !QDir(dir).exists()) return {};
    const QString parent = QFileInfo(dir).absolutePath();
    const QString trash = parent + QStringLiteral("/.shadow-trash-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    if (QDir().rename(dir, trash)) return trash;
    return dir;
}

// MCQMH: UI 线程调用：先同步改名释放原路径，再把递归删除丢到线程池。
// 取消安装时版本目录/解压目录可能有几千个小文件，同步 removeRecursively
// 会让窗口长时间"未响应"。
inline void removeDirAsync(const QString& dir, std::function<void(bool)> done = nullptr)
{
    const QString target = detachDirForDelete(dir);
    if (target.isEmpty()) {
        if (done) done(true);
        return;
    }
    QThreadPool::globalInstance()->start([target, done]() {
        const bool ok = deleteDirRecursiveBlocking(target);
        if (done) done(ok);
    });
}

} // namespace CleanupGuard
} // namespace ShadowLauncher
