// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QStringList>

namespace ShadowLauncher::VersionJava {

// 只检查目录结构和 release 元数据。打开版本设置、导入整合包均不运行包内程序。
bool isRuntimeFolder(const QString& name);
bool isJavaExecutable(const QString& path);
QStringList discover(const QString& versionDir);
QString readVersion(const QString& executable);
bool compatible(int major, int required);

} // namespace ShadowLauncher::VersionJava
