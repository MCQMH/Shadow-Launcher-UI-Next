// SPDX-License-Identifier: AGPL-3.0-or-later
#include "version_java.h"

#include <QDir>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace ShadowLauncher::VersionJava {

bool isRuntimeFolder(const QString& name)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"(^\.?(?:java(?:runtime)?|openjdk|jdk|jre|runtimes?|jbr|graalvm|temurin|zulu|corretto)(?:[-_. +\d].*)?$)"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(name).hasMatch();
}

bool isJavaExecutable(const QString& path)
{
    const QFileInfo file(path);
    if (!file.isAbsolute() || !file.isFile()) return false;
    const auto name = file.fileName().toLower();
    if (name != QStringLiteral("java.exe") && name != QStringLiteral("javaw.exe")) return false;
    // 先排除损坏的文件、32 位程序和非 Windows 程序。真正的 JVM 版本和可运行性在启动时验证。
    QFile exe(path);
    if (!exe.open(QIODevice::ReadOnly) || exe.read(2) != "MZ" || !exe.seek(0x3c)) return false;
    QDataStream in(&exe);
    in.setByteOrder(QDataStream::LittleEndian);
    quint32 offset, signature;
    quint16 machine;
    in >> offset;
    if (in.status() != QDataStream::Ok || !exe.seek(offset)) return false;
    in >> signature >> machine;
    return in.status() == QDataStream::Ok && signature == 0x4550
        && (machine == 0x8664 || machine == 0xaa64);
}

bool compatible(int major, int required)
{
    if (required == 8) return major == 8;
    if (required == 16 || required == 17) return major >= required && major <= 21;
    return required > 0 && major >= required;
}

QString readVersion(const QString& executable)
{
    QFile release(QFileInfo(executable).absolutePath() + QStringLiteral("/../release"));
    if (!release.open(QIODevice::ReadOnly)) return {};
    const auto lines = release.read(64 * 1024).split('\n');
    for (const auto& line : lines) {
        if (line.startsWith("JAVA_VERSION="))
            return QString::fromUtf8(line.mid(13).trimmed()).remove(QLatin1Char('"')).left(64);
    }
    return {};
}

QStringList discover(const QString& versionDir)
{
    const QFileInfo root(versionDir);
    if (!root.isDir() || root.isSymLink() || root.isJunction()) return {};
    const auto canonical = root.canonicalFilePath();
    if (canonical.isEmpty()) return {};
    const QString prefix = canonical + QLatin1Char('/');
    QStringList paths;
    int budget = 128;
    // 支持版本根、game/、.minecraft/，以及 java/21、runtime/.../windows-x64/...。
    // 普通子目录只看直接的 bin，不递归遍历 mods、存档、资源等。
    auto visit = [&](auto&& self, const QString& home, int depth, bool base) -> void {
        if (--budget < 0) return;
        const QDir dir(home);
        for (const auto& name : {QStringLiteral("bin/java.exe"), QStringLiteral("bin/javaw.exe")}) {
            const QFileInfo exe(dir.filePath(name));
            if (!exe.isFile() || !exe.canonicalFilePath().startsWith(prefix, Qt::CaseInsensitive)
                || !isJavaExecutable(exe.absoluteFilePath()))
                continue;
            if (dir.exists(QStringLiteral("bin/server/jvm.dll"))
                || dir.exists(QStringLiteral("jre/bin/server/jvm.dll"))
                || dir.exists(QStringLiteral("bin/compressedrefs/jvm.dll"))
                || dir.exists(QStringLiteral("bin/default/jvm.dll"))) {
                paths.append(exe.absoluteFilePath());
                return;
            }
        }
        if (depth <= 0) return;
        const auto children = dir.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot
                                                | QDir::NoSymLinks, QDir::Name);
        for (const auto& child : children) {
            if (budget <= 0) break;
            if (child.isJunction()) continue;
            const auto name = child.fileName().toLower();
            const bool game = base && home == versionDir
                && (name == QStringLiteral("game") || name == QStringLiteral(".minecraft"));
            const int next = base && !game && !isRuntimeFolder(name) ? 0 : depth - 1;
            self(self, child.absoluteFilePath(), next, game);
        }
    };
    visit(visit, versionDir, 5, true);
    return paths;
}

} // namespace ShadowLauncher::VersionJava
