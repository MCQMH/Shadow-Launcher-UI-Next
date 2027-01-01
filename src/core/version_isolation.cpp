// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2025-2026 影 / Shadow / xiaole1173
#include "version_isolation.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace ShadowLauncher {

// ============================================================
// Constructor
// ============================================================

VersionIsolation::VersionIsolation(QObject* parent)
    : QObject(parent)
{
}

// ============================================================
// Game directory
// ============================================================

void VersionIsolation::setGameDir(const QString& dir)
{
    m_gameDir = dir;
}

// ============================================================
// Isolated versions
// ============================================================

bool VersionIsolation::isVersionIsolated(const QString& versionId) const
{
    // 外部目录：按实际布局判断。
    // 规则：游戏数据目录位于版本目录内（含 legacy game/ 子目录）→ 视为隔离。
    if (m_folderLayout != MinecraftLayout::Unknown) {
        const QString gd = QDir::toNativeSeparators(QDir::cleanPath(getVersionGameDir(versionId)));
        const QString verDir = QDir::toNativeSeparators(
            QDir::cleanPath(m_gameDir + QStringLiteral("/versions/") + versionId));
        const QString gameSub = QDir::toNativeSeparators(
            QDir::cleanPath(verDir + QStringLiteral("/game")));
        return !gd.isEmpty()
            && (gd == verDir || gd == gameSub || gd.startsWith(verDir + QLatin1Char('\\')));
    }

    return true;
}

void VersionIsolation::markForeignIsolated(const QString& versionId)
{
    // 仅外部模式：共享目录内新装版本打 .isolated 标记 → resolveVersionGameDir
    // 优先识别为隔离（游戏数据落 versions/<id>，不污染共享根目录）。
    // 该标记是本启动器的辅助文件，不影响原启动器对目录的解析。
    if (m_folderLayout == MinecraftLayout::Unknown || versionId.isEmpty()) return;

    const QString verDir = m_gameDir + QStringLiteral("/versions/") + versionId;
    QDir().mkpath(verDir);
    const QString marker = verDir + QStringLiteral("/.isolated");
    QFile f(marker);
    if (!QFileInfo::exists(marker)) {
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write("isolated");
            f.close();
        }
    }
}

// ── 检查目录是否非空（排除旧代码 mkpath 产物）──
static bool isDirNonEmpty(const QString& path)
{
    QDir dir(path);
    return dir.exists()
        && !dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
}

// ============================================================
// Get version game directory
// ============================================================

QString VersionIsolation::getVersionGameDir(const QString& versionId) const
{
    if (m_gameDir.isEmpty()) return {};

    // 外部目录：布局感知解析（版本隔离/非隔离均正确），不强制本启动器的隔离形态
    if (m_folderLayout != MinecraftLayout::Unknown) {
        return resolveVersionGameDir(m_gameDir, versionId, m_folderLayout);
    }

    const QString verDir = m_gameDir + QStringLiteral("/versions/") + versionId;
    const QString gameDir = verDir + QStringLiteral("/game");

    // 保留已有旧版 game/ 布局：game/ 非空 → game/；否则 → 版本文件夹根。
    if (isDirNonEmpty(gameDir))
        return gameDir;
    return verDir;
}

// ============================================================
// Migrate version to isolated
// ============================================================

bool VersionIsolation::migrateToIsolated(const QString& versionId)
{
    // 外部目录只读模式：不允许迁移（会创建 .isolated 标记，破坏原结构）
    if (m_folderLayout != MinecraftLayout::Unknown) {
        return false;
    }

    const QString verDir = m_gameDir + QStringLiteral("/versions/") + versionId;
    const QString jsonFile = verDir + QStringLiteral("/") + versionId + QStringLiteral(".json");

    if (!QFileInfo::exists(jsonFile)) {
        return false;
    }

    // 2026-08-19：彻底废除 game/ 子目录 —— 迁移走散装布局（游戏数据留在版本目录根，
    // 与 2026-08-07 改版后的下载安装形态一致），仅打 .isolated 标记。
    QDir().mkpath(verDir);

    // Create .isolated marker
    const QString marker = verDir + QStringLiteral("/.isolated");
    if (!QFileInfo::exists(marker)) {
        QFile f(marker);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write("isolated");
            f.close();
        }
    }

    return true;
}

} // namespace ShadowLauncher
