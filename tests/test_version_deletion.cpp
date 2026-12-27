// SPDX-License-Identifier: AGPL-3.0-or-later
#include "backend/settings_backend.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>

using namespace ShadowLauncher;

static int failures = 0;

static void check(bool result, const char* message)
{
    std::fprintf(stderr, "[%s] %s\n", result ? "PASS" : "FAIL", message);
    if (!result) ++failures;
}

static void writeFile(const QString& path, const QByteArray& contents)
{
    QFile file(path);
    check(QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
              && file.write(contents) == contents.size(), "fixture written");
}

static void makeVersion(const QString& gameDir, const QString& directory, const QString& parent = {},
                        const QString& jsonId = {}, const QString& fileName = {})
{
    const QString root = gameDir + "/versions/" + directory;
    QJsonObject json{{"id", jsonId.isEmpty() ? directory : jsonId},
                     {"type", "release"}, {"mainClass", "net.minecraft.client.main.Main"}};
    if (!parent.isEmpty()) json.insert("inheritsFrom", parent);
    writeFile(root + '/' + (fileName.isEmpty() ? directory + ".json" : fileName), QJsonDocument(json).toJson());
    writeFile(root + "/saves/world/level.dat", "saved world");
}

static bool worldExists(const QString& gameDir, const QString& directory)
{
    QFile file(gameDir + "/versions/" + directory + "/saves/world/level.dat");
    return file.open(QIODevice::ReadOnly) && file.readAll() == "saved world";
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    QCoreApplication::setOrganizationName("ShadowDeletionTest");
    QCoreApplication::setApplicationName("VersionDeletionTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.filePath("settings"));
    const QString gameDir = temp.filePath("game");
    SettingsBackend settings;
    settings.setMinecraftDir(gameDir);

    const auto status = [](const QVariantMap& result) { return result.value("status").toString(); };
    const QStringList independent{"1.21.1-backup", "1.21.1-fabric", "1.21.10"};
    makeVersion(gameDir, "1.21.1");
    for (const QString& directory : independent) makeVersion(gameDir, directory);
    writeFile(gameDir + "/assets/indexes/1.21.1.json", "shared index");
    writeFile(gameDir + "/libraries/shared.jar", "shared library");

    check(status(settings.checkVersionDeletion("1.21.1")) == "ready", "independent instances do not block deletion");
    check(worldExists(gameDir, "1.21.1"), "preview/cancel leaves selected world untouched");
    check(status(settings.deleteVersion("1.21.1")) == "deleted", "selected instance deleted");
    check(!QDir(gameDir + "/versions/1.21.1").exists(), "selected directory removed");
    for (const QString& directory : independent)
        check(worldExists(gameDir, directory), "independent instance and save preserved");
    check(QFile::exists(gameDir + "/assets/indexes/1.21.1.json"), "shared asset index preserved");
    check(QFile::exists(gameDir + "/libraries/shared.jar"), "shared library preserved");

    makeVersion(gameDir, "renamed-parent", {}, "base-id", "custom.json");
    makeVersion(gameDir, "custom-child", "base-id");
    makeVersion(gameDir, "grandchild", "custom-child");
    makeVersion(gameDir, "directory-child", "renamed-parent");
    const QVariantMap blocked = settings.checkVersionDeletion("renamed-parent");
    check(status(blocked) == "dependent", "real inheritance blocks parent deletion");
    check(blocked.value("dependents").toStringList() == QStringList{"custom-child", "directory-child", "grandchild"},
          "JSON id, directory fallback and indirect descendants all reported");
    check(status(settings.deleteVersion("renamed-parent")) == "dependent", "backend enforces dependency guard");
    check(worldExists(gameDir, "renamed-parent") && worldExists(gameDir, "grandchild"), "blocked deletion changes no files");
    check(status(settings.deleteVersion("grandchild")) == "deleted", "child may be deleted without its parent");
    check(worldExists(gameDir, "custom-child"), "parent survives child deletion");

    makeVersion(gameDir, "late-parent");
    check(status(settings.checkVersionDeletion("late-parent")) == "ready", "initial confirmation permitted");
    makeVersion(gameDir, "late-child", "late-parent");
    check(status(settings.deleteVersion("late-parent")) == "dependent", "new dependency after preview is caught");
    check(worldExists(gameDir, "late-parent"), "new dependency prevents any removal");

    makeVersion(gameDir, "cycle-a", "cycle-b");
    makeVersion(gameDir, "cycle-b", "cycle-a");
    check(status(settings.deleteVersion("cycle-a")) == "dependent", "cycle handled without recursive loop");
    check(status(settings.deleteVersion("..")) == "invalid", "path traversal rejected");
    check(status(settings.deleteVersion("missing")) == "missing", "nonexistent instance is not reported deleted");

#ifdef Q_OS_WIN
    const QString outside = temp.filePath("outside");
    writeFile(outside + "/sentinel.txt", "outside data");
    makeVersion(gameDir, "with-link");
    const auto makeJunction = [](const QString& link, const QString& target) {
        return QProcess::execute("cmd.exe", {"/c", "mklink", "/J", QDir::toNativeSeparators(link),
                                                QDir::toNativeSeparators(target)}) == 0;
    };
    const QString linkedVersion = gameDir + "/versions/linked-version";
    check(makeJunction(linkedVersion, outside), "top-level junction fixture created");
    check(status(settings.deleteVersion("linked-version")) == "linked", "top-level junction rejected");
    check(QDir().rmdir(linkedVersion), "test junction removed");
    check(makeJunction(gameDir + "/versions/with-link/linked-data", outside), "nested junction fixture created");
    check(status(settings.deleteVersion("with-link")) == "deleted", "nested junction removed with selected instance");
    check(QFile::exists(outside + "/sentinel.txt"), "junction target not touched");
#endif

    return failures != 0;
}
