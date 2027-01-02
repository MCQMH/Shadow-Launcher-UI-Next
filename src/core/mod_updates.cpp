// SPDX-License-Identifier: AGPL-3.0-or-later
#include "mod_updates.h"
#include "modpack/modpack_common.h"
#include "modpack/mod_download_engine.h"
#include "modpack/zip_archive.h"
#include "../utils/logger.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUuid>

namespace ShadowLauncher::ModUpdates {
namespace {
constexpr qint64 kMaxJar = 256 * 1024 * 1024;
constexpr qint64 kMaxJson = 32 * 1024 * 1024;
const QString mr = QStringLiteral("https://api.modrinth.com/v2/");
const QString cf = QStringLiteral("https://api.curseforge.com/v1/");
const QString cfMirror = QStringLiteral("https://mod.mcimirror.top/curseforge/v1/");

QByteArray digest(const QByteArray& data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex();
}

bool validUrl(const QUrl& url)
{
    const auto host = url.host();
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty()
        && url.port(443) == 443 && (host == "cdn.modrinth.com" || host.endsWith(".forgecdn.net")
            || (host == "mod.mcimirror.top" && url.path().startsWith("/files/")));
}

bool validFile(const QString& name)
{
    static const QRegularExpression unsafe(R"rx([\\/:*?"<>|\x00-\x1f]|^(?:con|prn|aux|nul|com\d|lpt\d)\.)rx",
                                           QRegularExpression::CaseInsensitiveOption);
    return name.size() > 4 && name.size() <= 240 && name == name.trimmed() && !name.startsWith('.')
        && name.endsWith(".jar", Qt::CaseInsensitive) && !unsafe.match(name).hasMatch();
}

bool newer(const QJsonObject& old, const QJsonObject& next, const QString& key)
{
    const auto date = [&](const QJsonObject& o) {
        return QDateTime::fromString(o.value(key).toString(), Qt::ISODateWithMs);
    };
    return date(old).isValid() && date(next) > date(old) && old["id"] != next["id"];
}

bool safeCandidate(Candidate& c, const QJsonObject& artifact, const QByteArray& sha,
                   const QString& filename, const QUrl& url, const char* lengthKey)
{
    static const QRegularExpression hash("^[a-f0-9]{40}$");
    c.size = artifact.value(QLatin1String(lengthKey)).toInteger();
    if (!validUrl(url) || !validFile(filename) || !hash.match(QString::fromLatin1(sha)).hasMatch()
        || sha == c.originalSha1 || c.size <= 0 || c.size > kMaxJar
        || c.current.isEmpty() || c.target.isEmpty() || c.current == c.target) return false;
    c.targetFile = filename;
    if (c.file.endsWith(".disabled", Qt::CaseInsensitive)) c.targetFile += ".disabled";
    c.targetSha1 = sha;
    c.url = url;
    c.sources = {url.toString()};
    return true;
}

bool matchMr(const Context& ctx, const QJsonObject& old, const QJsonObject& next, Candidate& c)
{
    if (old["project_id"].toString().isEmpty() || old["project_id"] != next["project_id"]
        || !newer(old, next, "date_published") || next["version_type"] != "release"
        || !next["game_versions"].toArray().contains(ctx.mc)
        || !next["loaders"].toArray().contains(ctx.loader)) return false;
    c.current = old["version_number"].toString();
    c.target = next["version_number"].toString();
    c.source = "Modrinth";
    const auto files = next["files"].toArray();
    for (const auto& f : files) {
        const auto artifact = f.toObject();
        if (files.size() != 1 && !artifact["primary"].toBool()) continue;
        return safeCandidate(c, artifact, artifact["hashes"]["sha1"].toString().toLatin1(),
                             artifact["filename"].toString(), QUrl(artifact["url"].toString()), "size");
    }
    return false;
}

QByteArray cfSha(const QJsonObject& file)
{
    for (const QJsonValue h : file["hashes"].toArray())
        if (h["algo"].toInt() == 1) return h["value"].toString().toLatin1().toLower();
    return {};
}

bool matchCf(const Context& ctx, const QJsonObject& old, const QJsonArray& files, Candidate& c)
{
    QJsonObject best = old;
    Candidate update;
    for (const auto& v : files) {
        const auto file = v.toObject();
        const auto tags = file["gameVersions"].toVariant().toStringList();
        if (file["modId"] != old["modId"] || file["releaseType"].toInt() != 1
            || !file["isAvailable"].toBool() || !tags.contains(ctx.mc)
            || !tags.contains(ctx.loader, Qt::CaseInsensitive) || !newer(best, file, "fileDate")) continue;
        Candidate candidate = c;
        candidate.source = "CurseForge";
        candidate.current = old["displayName"].toString();
        candidate.target = file["displayName"].toString();
        QStringList urls;
        for (const auto& variant : expandCfDownloadUrls(file["downloadUrl"].toString())) {
            if (validUrl(QUrl(variant))) urls.append(variant);
        }
        const qint64 fileId = file["id"].toInteger();
        const QString name = file["fileName"].toString();
        if (fileId > 0 && validFile(name)) {
            urls.append(QStringLiteral("https://mod.mcimirror.top/files/%1/%2/%3")
                .arg(fileId / 1000).arg(fileId % 1000).arg(QString::fromLatin1(QUrl::toPercentEncoding(name))));
        }
        urls.removeDuplicates();
        if (urls.isEmpty() || !safeCandidate(candidate, file, cfSha(file), name,
                                             QUrl(urls.first()), "fileLength")) continue;
        candidate.sources = urls;
        best = file;
        update = candidate;
    }
    if (old == best) return false;
    c = update;
    return true;
}
} // namespace

// 请求全部在工作线程串行执行。只有 CF 官方接口能收到认证头，不向下载地址传递。
Fetch network(const QString& cfKey, Cancel cancel)
{
    auto manager = std::make_shared<QNetworkAccessManager>();
    return [manager, cfKey, cancel](const QUrl& url, const QByteArray& body, qint64 limit,
                                      const FetchProgress& progress) -> QByteArray {
        if (*cancel || (url.host() == "api.curseforge.com" && cfKey.isEmpty())) return {};
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "ShadowLauncher-Dev-Team/Shadow-Launcher-UI-Next (mod updates)");
        request.setTransferTimeout(20000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        if (url.host() == "api.curseforge.com" && url.scheme() == "https")
            request.setRawHeader("x-api-key", cfKey.toUtf8());
        if (!body.isEmpty()) request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        auto* reply = body.isEmpty() ? manager->get(request) : manager->post(request, body);
        QEventLoop loop;
        QTimer timer;
        QElapsedTimer elapsed;
        elapsed.start();
        qint64 lastBytes = 0, lastSample = 0;
        const auto report = [&]() {
            if (!progress) return;
            const qint64 received = qBound<qint64>(0, reply->bytesAvailable(), limit);
            const qint64 now = elapsed.elapsed();
            const qint64 interval = now - lastSample;
            const qint64 speed = interval > 0
                ? qMax<qint64>(0, received - lastBytes) * 1000 / interval : 0;
            progress(received, speed);
            lastBytes = received;
            lastSample = now;
        };
        QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
            if (*cancel) reply->abort();
            else report();
        });
        QObject::connect(reply, &QNetworkReply::downloadProgress, &loop,
                         [=](qint64 received, qint64 total) {
            if (received > limit || total > limit) reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timer.start(150);
        if (!reply->isFinished()) loop.exec();
        report();
        const bool ok = reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && reply->bytesAvailable() <= limit;
        const auto bytes = ok ? reply->readAll() : QByteArray();
        reply->deleteLater();
        return bytes;
    };
}

Scan check(const Context& ctx, const Fetch& fetch, bool useCurseForge, Cancel cancel)
{
    Scan scan;
    const auto files = QDir(ctx.dir).entryInfoList({"*.jar", "*.jar.disabled"},
        QDir::Files | QDir::NoSymLinks, QDir::Name);
    scan.total = files.size();
    scan.unknown = scan.total;
    auto json = [&](const QUrl& url, const QJsonObject& body = {}) {
        const auto bytes = body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
        const auto doc = QJsonDocument::fromJson(fetch(url, bytes, kMaxJson, {}));
        if (!doc.isObject() || doc.object().contains("error")) scan.incomplete = true;
        return doc.object();
    };
    auto cfJson = [&](const QString& path, const QJsonObject& body = {}) {
        const auto bytes = body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
        const auto valid = [&](const QJsonObject& obj) {
            if (path.startsWith("fingerprints/")) return obj["data"]["exactMatches"].isArray();
            return obj["data"].isArray();
        };
        auto result = QJsonDocument::fromJson(fetch(QUrl(cfMirror + path), bytes, kMaxJson, {})).object();
        if (!valid(result) && !*cancel)
            result = QJsonDocument::fromJson(fetch(QUrl(cf + path), bytes, kMaxJson, {})).object();
        if (!valid(result)) scan.incomplete = true;
        return result;
    };
    // 一次识别一批已装文件，不把文件名、实例名或路径发往资源平台。
    for (int i = 0; i < files.size() && !*cancel; i += 100) {
        QJsonArray hashes;
        QList<Candidate> local;
        QHash<QByteArray, quint32> fingerprints;
        for (int j = i; j < qMin<qsizetype>(i + 100, files.size()) && !*cancel; ++j) {
            QFile in(files[j].absoluteFilePath());
            if (!in.open(QIODevice::ReadOnly) || in.size() <= 0 || in.size() > kMaxJar) continue;
            const auto bytes = in.readAll();
            if (bytes.size() != in.size()) continue;
            Candidate c;
            c.file = files[j].fileName();
            c.originalSha1 = digest(bytes);
            hashes.append(QString::fromLatin1(c.originalSha1));
            if (useCurseForge) fingerprints.insert(c.originalSha1, cfMurmurHash2(bytes));
            local.append(c);
        }
        if (hashes.isEmpty() || *cancel) continue;
        QJsonObject request{{"hashes", hashes}, {"algorithm", "sha1"}};
        const auto installed = json(mr + "version_files", request);
        request.insert("game_versions", QJsonArray{ctx.mc});
        request.insert("loaders", QJsonArray{ctx.loader});
        request.insert("version_types", QJsonArray{"release"});
        const auto latest = installed.isEmpty() ? QJsonObject() : json(mr + "version_files/update", request);
        QJsonArray unrecognized;
        QSet<QString> updated;
        for (auto& c : local) {
            const auto sha = QString::fromLatin1(c.originalSha1);
            const auto old = installed.value(sha).toObject();
            if (!old.isEmpty()) {
                --scan.unknown;
                if (matchMr(ctx, old, latest.value(sha).toObject(), c)) {
                    scan.updates.append(c);
                    updated.insert(c.file);
                }
            }
            if (useCurseForge && !updated.contains(c.file))
                unrecognized.append(qint64(fingerprints.value(c.originalSha1)));
        }
        if (unrecognized.isEmpty() || *cancel) continue;
        const auto data = cfJson("fingerprints/432", {{"fingerprints", unrecognized}})["data"].toObject();
        if (!data["exactMatches"].isArray()) scan.incomplete = true;
        QHash<QByteArray, QJsonObject> matches;
        for (const QJsonValue hit : data["exactMatches"].toArray()) {
            const auto file = hit["file"].toObject();
            const auto sha = cfSha(file);
            if (fingerprints.contains(sha) && file["fileFingerprint"].toInteger(-1) == fingerprints.value(sha))
                matches.insert(sha, file);
        }
        for (auto& c : local) {
            if (*cancel) break;
            if (updated.contains(c.file)) continue;
            const auto old = matches.value(c.originalSha1);
            const int id = old["modId"].toInt();
            if (id <= 0) continue;
            if (!installed.contains(QString::fromLatin1(c.originalSha1))) --scan.unknown;
            constexpr int pageSize = 50;
            const auto url = QStringLiteral("mods/%1/files?gameVersion=%2&modLoaderType=%3&pageSize=%4")
                .arg(id).arg(QString::fromLatin1(QUrl::toPercentEncoding(ctx.mc))).arg(ctx.cfLoader).arg(pageSize);
            QJsonArray versions;
            bool complete = false;
            while (!*cancel) {
                const qsizetype index = versions.size();
                const auto reply = cfJson(url + QStringLiteral("&index=%1").arg(index));
                const auto data = reply.value("data");
                if (!data.isArray()) break;
                const auto page = data.toArray();
                const auto pagination = reply.value("pagination").toObject();
                const auto total = pagination.value("totalCount").toInteger(-1);
                if (pagination.value("index").toInteger(index) != index) break;
                for (const auto& file : page) versions.append(file);
                if (total >= 0 ? versions.size() >= total : page.size() < pageSize) {
                    complete = true;
                    break;
                }
                if (page.isEmpty()) break;
            }
            if (!complete) scan.incomplete = true;
            else if (matchCf(ctx, old, versions, c)) scan.updates.append(c);
        }
    }
    return scan;
}

namespace {
QString tr(const char* text) { return QCoreApplication::translate("ModUpdates", text); }

QString enabledName(QString name)
{
    if (name.endsWith(".disabled", Qt::CaseInsensitive)) name.chop(9);
    return name;
}

bool conflict(const QDir& dir, const Candidate& c)
{
    const auto name = enabledName(c.targetFile);
    for (const QString& other : {name, name + ".disabled"}) {
        const QFileInfo file(dir.filePath(other));
        if (other.compare(c.file, Qt::CaseInsensitive) != 0 && (file.exists() || file.isSymLink()))
            return true;
    }
    return false;
}
} // namespace

Download downloader(const QString& cfKey)
{
    return [cfKey](const QList<DownloadFile>& files, Cancel cancel, const TransferObserver& observer) {
        using Engine = ShadowDownloader::ModDownloadEngine;
        Engine engine;
        engine.setMaxThreads(12);
        engine.setCfApiKey(cfKey);
        QHash<QString, qsizetype> indices;
        QList<TransferProgress> previous(files.size());
        for (qsizetype i = 0; i < files.size(); ++i) {
            const auto& f = files[i];
            indices.insert(f.path, i);
            engine.addFile(f.path, QFileInfo(f.path).fileName(), f.sources, f.size, f.sha1);
        }
        QEventLoop loop;
        QTimer timer;
        QElapsedTimer sampleClock;
        const auto sample = [&] {
            const qint64 elapsed = qMax<qint64>(1, sampleClock.restart());
            for (const auto& file : engine.fileStatuses()) {
                const qsizetype i = indices.value(file.path);
                const qint64 received = qBound<qint64>(0, file.received, files[i].size);
                TransferProgress progress;
                progress.received = received;
                if (file.state == Engine::FileState::Complete) {
                    progress.stage = TransferStage::Verifying;
                } else if (file.state == Engine::FileState::Downloading) {
                    progress.stage = TransferStage::Downloading;
                    progress.speed = qMax<qint64>(0, received - previous[i].received) * 1000 / elapsed;
                }
                if (observer && !(progress == previous[i])) observer(i, progress);
                previous[i] = progress;
            }
        };
        QObject::connect(&engine, &Engine::logMessage, &loop, [](const QString& message) {
            qCInfo(logMod).noquote() << message;
        });
        QObject::connect(&engine, &Engine::allFinished, &loop, &QEventLoop::quit);
        QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
            if (*cancel) {
                engine.cancel();
                loop.quit();
            } else {
                sample();
            }
        });
        if (*cancel || files.isEmpty()) return;
        sampleClock.start();
        timer.start(150);
        engine.start();
        if (engine.isRunning()) loop.exec();
        if (!*cancel) sample();
    };
}

Batch prepare(const Context& ctx, const QList<Candidate>& selected, const Download& download,
              Cancel cancel, const TransferObserver& observer)
{
    Batch batch;
    batch.selected = selected;
    const QDir dir(ctx.dir);
    batch.staging = std::make_shared<QTemporaryDir>(dir.filePath(".shadow-update-XXXXXX"));
    if (!batch.staging->isValid()) {
        batch.error = tr("无法创建更新临时目录");
        return batch;
    }
    QSet<QString> names;
    QList<DownloadFile> transfers;
    for (qsizetype index = 0; index < selected.size() && !*cancel; ++index) {
        const auto& c = selected.at(index);
        const auto target = enabledName(c.targetFile).toLower();
        if (!validFile(enabledName(c.file)) || !validFile(target) || names.contains(target)
            || conflict(dir, c) || !validUrl(c.url) || c.size <= 0 || c.size > kMaxJar) {
            batch.error = tr("文件名冲突或下载信息无效，未替换任何 Mod：%1").arg(c.targetFile);
            return batch;
        }
        names.insert(target);
        const QStringList sources = c.sources.isEmpty() ? QStringList{c.url.toString()} : c.sources;
        for (const auto& source : sources) {
            if (!validUrl(QUrl(source))) {
                batch.error = tr("文件名冲突或下载信息无效，未替换任何 Mod：%1").arg(c.targetFile);
                return batch;
            }
        }
        transfers.append({batch.staging->filePath(c.targetFile + ".part"), sources, c.size, c.targetSha1});
    }
    if (*cancel) return batch;
    download(transfers, cancel, observer);
    for (qsizetype index = 0; index < selected.size() && !*cancel; ++index) {
        const auto& c = selected[index];
        const auto& transfer = transfers[index];
        QFile file(transfer.path);
        QCryptographicHash hash(QCryptographicHash::Sha1);
        if (!file.open(QIODevice::ReadOnly) || file.size() != c.size || !hash.addData(&file)
            || hash.result().toHex() != c.targetSha1) {
            batch.error = tr("下载或校验失败，未替换任何 Mod：%1").arg(c.targetFile);
            return batch;
        }
        file.close();
        if (observer) observer(index, {c.size, 0, TransferStage::Verifying});
        ZipArchive jar;
        if (!jar.open(transfer.path) || !(jar.hasEntry("fabric.mod.json") || jar.hasEntry("quilt.mod.json")
            || jar.hasEntry("META-INF/mods.toml") || jar.hasEntry("META-INF/neoforge.mods.toml")
            || jar.hasEntry("mcmod.info") || jar.hasEntry("litemod.json"))) {
            batch.error = tr("下载的文件不是可识别的 Mod：%1").arg(c.targetFile);
            return batch;
        }
        if (observer) observer(index, {c.size, 0, TransferStage::Ready});
    }
    // 下载期间用户可能在别处改动了文件。整批摘要复核后才允许进入替换阶段。
    for (const auto& c : selected) {
        if (*cancel) break;
        QFile file(dir.filePath(c.file));
        const QFileInfo old(file);
        QCryptographicHash hash(QCryptographicHash::Sha1);
        if (old.isSymLink() || !file.open(QIODevice::ReadOnly) || !hash.addData(&file)
            || hash.result().toHex() != c.originalSha1) {
            batch.error = tr("原文件已变化，请重新检查：%1").arg(c.file);
            return batch;
        }
        batch.modified.append(old.lastModified());
    }
    return batch;
}

QString commit(const Context& ctx, const Batch& batch)
{
    if (!batch.error.isEmpty()) return batch.error;
    if (ctx.inUse || !batch.staging || batch.modified.size() != batch.selected.size())
        return tr("当前无法替换，请关闭游戏后重新检查");
    const QDir dir(ctx.dir);
    const QDir backups(dir.absoluteFilePath("../.shadow-mod-backups"));
    const QFileInfo backupRoot(backups.absolutePath());
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    if (backupRoot.isSymLink() || backupRoot.isJunction() || !backups.mkpath(id))
        return tr("无法创建备份目录，更新已停止");
    const auto backup = [&](const Candidate& c) { return backups.filePath(id + "/" + c.file + ".bak"); };
    int installed = 0;
    bool restored = true;
    for (const auto& c : batch.selected) {
        const QFileInfo original(dir.filePath(c.file));
        if (original.isSymLink() || !original.isFile() || original.lastModified() != batch.modified[installed]
            || conflict(dir, c) || !QFile::rename(original.filePath(), backup(c))) break;
        if (!QFile::rename(batch.staging->filePath(c.targetFile + ".part"), dir.filePath(c.targetFile))) {
            restored = QFile::rename(backup(c), original.filePath());
            break;
        }
        ++installed;
    }
    if (installed == batch.selected.size()) return {};
    while (installed > 0) {
        const auto& c = batch.selected.at(--installed);
        if (!QFile::rename(dir.filePath(c.targetFile), batch.staging->filePath(c.targetFile + ".part"))
            || !QFile::rename(backup(c), dir.filePath(c.file))) restored = false;
    }
    if (!restored) return tr("恢复不完整，请检查备份目录：%1").arg(backups.filePath(id));
    backups.rmdir(id);
    return tr("替换失败，已保留原版本。请检查文件占用或重名");
}

} // namespace ShadowLauncher::ModUpdates
