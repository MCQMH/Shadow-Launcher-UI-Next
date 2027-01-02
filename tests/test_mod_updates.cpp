// SPDX-License-Identifier: AGPL-3.0-or-later
#include "core/mod_updates.h"
#include "core/modpack/cf_download_request.h"
#include "core/modpack/modpack_common.h"
#include "core/modpack/zip_archive.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <algorithm>
#include <cstdio>

using namespace ShadowLauncher;
using namespace ShadowLauncher::ModUpdates;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid() || !QDir(root.path()).mkdir("mods")) return 2;
    if (app.arguments().size() >= 4 && app.arguments().at(1) == "--live-cf-redirect") {
        const auto args = app.arguments();
        if (args.size() % 2 != 0) return 2;
        QList<DownloadFile> files;
        for (qsizetype i = 2; i < args.size(); i += 2) {
            QFile reference(args[i + 1]);
            QCryptographicHash hash(QCryptographicHash::Sha1);
            if (!reference.open(QIODevice::ReadOnly) || !hash.addData(&reference)) return 2;
            const QString path = root.filePath(QString::number(i) + "-" + QFileInfo(reference).fileName());
            files.append({path, {args[i]}, reference.size(), hash.result().toHex()});
        }
        const auto cancel = std::make_shared<std::atomic_bool>(false);
        QElapsedTimer elapsed;
        elapsed.start();
        // 公共 CDN 端点可用测试占位 Key 验证认证请求的跳转，无需读取本机凭据。
        downloader("regression-test-placeholder")(files, cancel, {});
        for (const auto& file : files) {
            QFile installed(file.path);
            QCryptographicHash hash(QCryptographicHash::Sha1);
            if (!installed.open(QIODevice::ReadOnly) || installed.size() != file.size
                || !hash.addData(&installed) || hash.result().toHex() != file.sha1) {
                std::fprintf(stderr, "live CF redirect failed: %s\n", qPrintable(QFileInfo(file.path).fileName()));
                return 3;
            }
            std::printf("live CF redirect and SHA-1 passed: %s\n", qPrintable(QFileInfo(file.path).fileName()));
        }
        std::printf("live CF redirects: %lld/%lld verified, %lld ms\n", static_cast<long long>(files.size()),
                    static_cast<long long>(files.size()), static_cast<long long>(elapsed.elapsed()));
        return 0;
    }
    if (app.arguments().size() == 3 && app.arguments().at(1) == "--live-cf") {
        const QString source = app.arguments().at(2);
        Context ctx{root.filePath("mods"), "1.20.1", "forge", 1};
        const QString oldName = QFileInfo(source).fileName();
        if (!QFile::copy(source, QDir(ctx.dir).filePath(oldName))) return 2;
        const auto cancel = std::make_shared<std::atomic_bool>(false);
        const auto scan = check(ctx, network({}, cancel), true, cancel);
        std::printf("live scan: total=%d updates=%lld unknown=%d incomplete=%d\n", scan.total,
                    static_cast<long long>(scan.updates.size()), scan.unknown, scan.incomplete);
        if (scan.updates.size() != 1 || scan.updates.first().source != "CurseForge") return 3;
        const auto& candidate = scan.updates.first();
        std::printf("CurseForge update: %s -> %s\n", qPrintable(candidate.file), qPrintable(candidate.targetFile));
        const auto batch = prepare(ctx, {candidate}, downloader({}), cancel);
        const auto error = commit(ctx, batch);
        if (!error.isEmpty()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
            return 4;
        }
        QDir backups(root.filePath(".shadow-mod-backups"));
        const auto folders = backups.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QFile installed(QDir(ctx.dir).filePath(candidate.targetFile));
        QFile backup(folders.size() == 1 ? backups.filePath(folders.first() + "/" + oldName + ".bak") : QString());
        QCryptographicHash installedHash(QCryptographicHash::Sha1), oldHash(QCryptographicHash::Sha1);
        if (!installed.open(QIODevice::ReadOnly) || !installedHash.addData(&installed)
            || installedHash.result().toHex() != candidate.targetSha1
            || !backup.open(QIODevice::ReadOnly) || !oldHash.addData(&backup)
            || oldHash.result().toHex() != candidate.originalSha1) return 5;
        std::printf("live download, hash verification, replacement and backup passed\n");
        return 0;
    }
    Context ctx{root.filePath("mods"), "1.21.1", "fabric", 4};
    QDir dir(ctx.dir);
    int failures = 0, checks = 0;
    auto expect = [&](bool ok, const char* label) {
        ++checks;
        if (!ok) { std::fprintf(stderr, "FAIL %s\n", label); ++failures; }
    };
    {
        using namespace ShadowDownloader;
        const QString key = "test-key";
        QNetworkRequest request(QUrl("https://edge.forgecdn.net/files/123/456/example.jar"));
        request.setRawHeader("Range", "bytes=1-9");
        configureCfAuthentication(request, key);
        expect(request.rawHeader("x-api-key") == key.toUtf8()
               && request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::ManualRedirectPolicy,
               "authenticated edge request uses manual redirects");
        const auto crossOrigin = redirectedCfRequest(request, QUrl("https://mediafilez.forgecdn.net/files/123/456/example.jar"), key, 0);
        expect(crossOrigin && crossOrigin->url().host() == "mediafilez.forgecdn.net"
               && !crossOrigin->hasRawHeader("x-api-key") && crossOrigin->rawHeader("Range") == "bytes=1-9"
               && crossOrigin->attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::NoLessSafeRedirectPolicy,
               "cross-origin CDN redirect strips credentials and preserves range");
        const auto sameOrigin = redirectedCfRequest(request, QUrl("/files/123/457/example.jar"), key, 1);
        expect(sameOrigin && sameOrigin->rawHeader("x-api-key") == key.toUtf8(), "same-origin redirect retains credentials");
        expect(!redirectedCfRequest(request, QUrl("http://edge.forgecdn.net/example.jar"), key, 0)
               && !redirectedCfRequest(request, QUrl("https://user@edge.forgecdn.net/example.jar"), key, 0)
               && !redirectedCfRequest(request, QUrl("/another.jar"), key, 10), "reject downgrade, user info and redirect loop");
        QNetworkRequest mirror(QUrl("https://mod.mcimirror.top/files/123/456/example.jar"));
        configureCfAuthentication(mirror, key);
        expect(!mirror.hasRawHeader("x-api-key"), "mirror never receives CF authentication header");
    }
    auto write = [&](QString file, QByteArray bytes) {
        QFile f(dir.filePath(file));
        expect(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "write fixture");
    };
    auto read = [&](QString file) {
        QFile f(dir.filePath(file));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const auto sha = [](QByteArray b) {
        return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha1).toHex());
    };
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    write("A.jar", "alpha");
    write("B.jar.disabled", "beta");
    write("local.jar", "unidentified");
    ZipArchive jar;
    expect(jar.openForWrite(root.filePath("new.jar")) &&
        jar.addData("fabric.mod.json", R"({"id":"test","version":"2"})") && jar.closeWrite(), "jar");
    QFile f(root.filePath("new.jar"));
    if (!f.open(QIODevice::ReadOnly)) return 2;
    const auto bytes = f.readAll();
    const QString oldDate = "2025-01-01T00:00:00Z", nextDate = "2025-02-01T00:00:00Z";
    const QJsonObject current{{"id","v1"},{"project_id","a"},{"date_published",oldDate},{"version_number","1"}};
    QJsonObject next{{"id","v2"},{"project_id","a"},{"date_published",nextDate},{"version_number","2"},
        {"version_type","release"},{"game_versions",QJsonArray{ctx.mc}},{"loaders",QJsonArray{"fabric"}},
        {"files",QJsonArray{QJsonObject{{"filename","A2.jar"},{"size",bytes.size()},
            {"url","https://cdn.modrinth.com/a.jar"},{"hashes",QJsonObject{{"sha1",sha(bytes)}}}}}}};
    auto cfFile = [&](int id, const QString& date, const QByteArray& data) {
        return QJsonObject{{"id",id},{"modId",77},{"displayName",QString::number(id)},
            {"fileDate",date},{"fileName","B2.jar"},{"isAvailable",true},{"releaseType",1},
            {"gameVersions",QJsonArray{"Fabric",ctx.mc}},{"downloadUrl","https://edge.forgecdn.net/b.jar"},
            {"fileLength",data.size()},{"hashes",QJsonArray{QJsonObject{{"algo",1},{"value",sha(data)}}}}};
    };
    auto cfInstalled = cfFile(1,oldDate,"beta");
    cfInstalled.insert("fileFingerprint",qint64(cfMurmurHash2("beta")));
    const QJsonObject hit{{"file",cfInstalled}};
    bool corrupt = false;
    bool paginated = false, failSecondPage = false, mirrorFails = false, mrRecognizesBoth = false;
    int cfPages = 0;
    Fetch mock = [&](const QUrl& url, const QByteArray& body, qint64, const FetchProgress& progress) -> QByteArray {
        const auto path = url.path();
        QJsonObject reply;
        if (path.endsWith("/version_files")) {
            reply.insert(sha("alpha"),current);
            if (mrRecognizesBoth) reply.insert(sha("beta"),current);
        }
        else if (path.endsWith("/version_files/update")) {
            const auto query = QJsonDocument::fromJson(body).object();
            expect(query["loaders"].toArray().contains(ctx.loader) &&
                   query["game_versions"].toArray().contains(ctx.mc), "request filters");
            reply.insert(sha("alpha"),next);
        } else if (path.contains("/fingerprints/")) {
            if (mirrorFails && url.host() == "mod.mcimirror.top") return {};
            expect(!path.endsWith('/'), "fingerprint endpoint has no trailing slash");
            reply.insert("data",QJsonObject{{"exactMatches",QJsonArray{hit}}});
        } else if (path.contains("/mods/77/files")) {
            ++cfPages;
            if (!paginated) {
                reply.insert("data", QJsonArray{cfFile(2, nextDate, bytes)});
            } else {
                const int index = QUrlQuery(url).queryItemValue("index").toInt();
                if (index == 0) {
                    QJsonArray prereleases;
                    for (int i = 0; i < 50; ++i) {
                        auto file = cfFile(100 + i, "2025-03-01T00:00:00Z", bytes);
                        file.insert("releaseType", 2);
                        prereleases.append(file);
                    }
                    reply.insert("data", prereleases);
                } else if (index == 50 && !failSecondPage) {
                    auto release = cfFile(2, nextDate, bytes);
                    release.insert("downloadUrl", "https://edge-service.overwolf.wtf/b.jar");
                    reply.insert("data", QJsonArray{release});
                } else {
                    return {};
                }
                reply.insert("pagination", QJsonObject{{"index", index}, {"totalCount", 51}});
            }
        } else if (path == "/a.jar" || path == "/b.jar") {
            if (progress) progress(bytes.size() / 2, 2048);
            return corrupt && path=="/b.jar" ? QByteArray(bytes.size(),'x') : bytes;
        }
        return QJsonDocument(reply).toJson();
    };
    Download mockDownload = [&](const QList<DownloadFile>& files, Cancel token, const TransferObserver& observe) {
        for (qsizetype i = 0; i < files.size() && !*token; ++i) {
            const auto& file = files[i];
            if (observe) observe(i, {0, 0, TransferStage::Downloading});
            const auto payload = mock(QUrl(file.sources.first()), {}, file.size, [&](qint64 received, qint64 speed) {
                if (observe) observe(i, {received, speed, TransferStage::Downloading});
            });
            if (*token) break;
            QFile out(file.path);
            expect(out.open(QIODevice::WriteOnly) && out.write(payload) == payload.size(), "write staged fixture");
        }
    };
    const auto scan = check(ctx,mock,true,cancel);
    expect(scan.updates.size()==2 && scan.unknown==1 && !scan.incomplete, "both providers");
    if (scan.updates.size()!=2) return 3;
    const auto a=scan.updates.first(), b=scan.updates.last();
    expect(a.source=="Modrinth" && b.source=="CurseForge" && b.targetFile=="B2.jar.disabled","source/state");
    mrRecognizesBoth = true;
    const auto crossListed = check(ctx, mock, true, cancel);
    expect(crossListed.updates.size() == 2 && crossListed.unknown == 1 && !crossListed.incomplete,
           "CurseForge fallback for Modrinth-recognized file without update");
    mrRecognizesBoth = false;
    mirrorFails = true;
    const auto official = check(ctx, mock, true, cancel);
    expect(official.updates.size() == 2 && !official.incomplete, "official fallback after mirror failure");
    mirrorFails = false;
    paginated = true;
    cfPages = 0;
    const auto paged = check(ctx, mock, true, cancel);
    expect(cfPages == 2 && !paged.incomplete && paged.updates.size() == 2,
           "find release on second CurseForge page");
    if (paged.updates.size() == 2) {
        const auto candidate = paged.updates.last();
        expect(candidate.url == QUrl("https://mediafilez.forgecdn.net/b.jar"),
               "normalize CurseForge service domain");
        expect(prepare(ctx, {candidate}, mockDownload, cancel).error.isEmpty(),
               "download normalized CurseForge URL");
    }
    failSecondPage = true;
    const auto partial = check(ctx, mock, true, cancel);
    expect(partial.incomplete && partial.updates.size() == 1,
           "failed CurseForge page reports incomplete check");
    paginated = false;
    next["loaders"]=QJsonArray{"forge"};
    expect(check(ctx,mock,false,cancel).updates.isEmpty(), "wrong loader");
    next["loaders"]=QJsonArray{"fabric"};
    next["game_versions"]=QJsonArray{"1.21"};
    expect(check(ctx,mock,false,cancel).updates.isEmpty(), "wrong patch");
    next["game_versions"]=QJsonArray{ctx.mc};
    next["date_published"]=oldDate;
    expect(check(ctx,mock,false,cancel).updates.isEmpty(), "not newer");
    const auto offline=check(ctx,[](auto&&...){return QByteArray();},false,cancel);
    expect(offline.incomplete && offline.updates.isEmpty(), "network failure");
    // Progress is measured from real HTTP chunks; no external API or game files are needed.
    QTcpServer server;
    if (server.listen(QHostAddress::LocalHost, 0)) {
        const QByteArray chunk(4096, 'a');
        int active = 0, peak = 0;
        bool leakedKey = false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
            auto* socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket,
                             [&, socket, chunk, request = QByteArray(), sent = false]() mutable {
                request += socket->readAll();
                if (sent || !request.contains("\r\n\r\n")) return;
                sent = true;
                leakedKey |= request.toLower().contains("x-api-key:");
                peak = qMax(peak, ++active);
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: 12288\r\nConnection: close\r\n\r\n");
                socket->write(chunk);
                QTimer::singleShot(350, socket, [socket, chunk] { socket->write(chunk); });
                QTimer::singleShot(700, socket, [&, socket, chunk] {
                    socket->write(chunk);
                    socket->disconnectFromHost();
                    --active;
                });
            });
        });
        QUrl url;
        url.setScheme("http");
        url.setHost(QHostAddress(QHostAddress::LocalHost).toString());
        url.setPort(server.serverPort());
        QList<QPair<qint64, qint64>> samples;
        const auto payload = network({}, cancel)(url, {}, chunk.size() * 3,
            [&](qint64 received, qint64 speed) { samples.append({received, speed}); });
        expect(payload == chunk.repeated(3), "real HTTP transfer");
        expect(std::any_of(samples.cbegin(), samples.cend(), [&](const auto& sample) {
            return sample.first > 0 && sample.first < payload.size() && sample.second > 0;
        }), "real intermediate bytes and download speed");
        expect(!samples.isEmpty() && samples.last().first == payload.size(), "real transfer final byte count");
        const auto source = QStringList{url.toString()};
        const auto sha1 = sha(payload).toLatin1();
        const QList<DownloadFile> transfers{{root.filePath("parallel-a.part"), source, payload.size(), sha1},
                                            {root.filePath("parallel-b.part"), source, payload.size(), sha1}};
        QSet<qsizetype> downloading;
        downloader("test-key")(transfers, cancel, [&](qsizetype index, const TransferProgress& progress) {
            if (progress.stage == TransferStage::Downloading && progress.received > 0 && progress.speed > 0)
                downloading.insert(index);
        });
        expect(peak >= 2 && downloading.size() == 2, "real engine concurrent requests and per-file progress");
        expect(!leakedKey, "CurseForge credentials are not sent to unrelated hosts");
        expect(QFileInfo(transfers[0].path).size() == payload.size() &&
               QFileInfo(transfers[1].path).size() == payload.size(), "both concurrent files verified and saved");
        const QList<DownloadFile> stopFiles{{root.filePath("cancelled.part"), source, payload.size(), sha1}};
        downloader({})(stopFiles, cancel, [&](qsizetype, const TransferProgress& progress) {
            if (progress.stage == TransferStage::Downloading && progress.received > 0) *cancel = true;
        });
        expect(*cancel && !QFileInfo::exists(stopFiles.first().path), "cancel real engine mid-transfer");
        *cancel = false;
    } else {
        expect(false, "start local HTTP progress fixture");
    }

    QTcpServer rangeServer;
    if (rangeServer.listen(QHostAddress::LocalHost, 0)) {
        const QByteArray payload(6 * 1024 * 1024, 'z');
        bool leakedKey = false;
        QObject::connect(&rangeServer, &QTcpServer::newConnection, &rangeServer, [&] {
            auto* socket = rangeServer.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket,
                             [&, socket, request = QByteArray(), sent = false]() mutable {
                request += socket->readAll();
                if (sent || !request.contains("\r\n\r\n")) return;
                sent = true;
                leakedKey |= request.toLower().contains("x-api-key:");
                const QRegularExpression range("Range: bytes=(\\d+)-(\\d*)", QRegularExpression::CaseInsensitiveOption);
                const auto match = range.match(QString::fromLatin1(request));
                const qint64 start = match.hasMatch() ? match.captured(1).toLongLong() : 0;
                const qint64 end = match.hasMatch() && !match.captured(2).isEmpty()
                    ? match.captured(2).toLongLong() : payload.size() - 1;
                const auto data = payload.mid(start, end - start + 1);
                QByteArray header = match.hasMatch() ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes "
                    + QByteArray::number(start) + "-" + QByteArray::number(end) + "/" + QByteArray::number(payload.size()) + "\r\n"
                    : QByteArray("HTTP/1.1 200 OK\r\n");
                header += "Content-Length: " + QByteArray::number(data.size()) + "\r\nConnection: close\r\n\r\n";
                socket->write(header);
                const qsizetype first = data.size() / 2;
                socket->write(data.first(first));
                QTimer::singleShot(500, socket, [socket, data, first] {
                    socket->write(data.sliced(first));
                    socket->disconnectFromHost();
                });
            });
        });
        const QString url = QStringLiteral("http://127.0.0.1:%1/mod.jar").arg(rangeServer.serverPort());
        const DownloadFile file{root.filePath("range.part"), {url}, payload.size(), sha(payload).toLatin1()};
        bool intermediate = false;
        downloader("test-key")({file}, cancel, [&](qsizetype, const TransferProgress& progress) {
            intermediate |= progress.stage == TransferStage::Downloading && progress.received > 0
                && progress.received < payload.size() && progress.speed > 0;
        });
        expect(intermediate && QFileInfo(file.path).size() == payload.size(), "segmented transfer per-file progress");
        expect(!leakedKey, "range probe and segments do not leak CurseForge credentials");
    } else {
        expect(false, "start local range fixture");
    }

    corrupt=true;
    expect(!prepare(ctx,{a,b},mockDownload,cancel).error.isEmpty() && read(a.file)=="alpha", "reject partial batch");
    corrupt=false;
    auto evil=a;evil.targetFile="../other.jar";
    expect(!prepare(ctx,{evil},mockDownload,cancel).error.isEmpty(), "reject traversal");
    evil=a;evil.url=QUrl("https://example.invalid/file.jar");
    expect(!prepare(ctx,{evil},mockDownload,cancel).error.isEmpty(), "reject foreign domain");
    write("A2.jar.disabled","existing");
    expect(!prepare(ctx,{a},mockDownload,cancel).error.isEmpty(), "disabled collision");
    dir.remove("A2.jar.disabled");
    write(a.file,"external change");
    expect(!prepare(ctx,{a},mockDownload,cancel).error.isEmpty(), "stale original");
    write(a.file,"alpha");
    QList<QPair<qsizetype, TransferProgress>> observed;
    auto batch=prepare(ctx,{a,b},mockDownload,cancel,
        [&](qsizetype index, const TransferProgress& progress) { observed.append({index, progress}); });
    expect(batch.error.isEmpty(),"prepare");
    expect(std::any_of(observed.cbegin(), observed.cend(), [&](const auto& item) {
        return item.first == 0 && item.second.stage == TransferStage::Downloading
            && item.second.received == bytes.size() / 2 && item.second.speed == 2048;
    }), "per-file intermediate transfer bytes and speed");
    expect(observed.size() == 8 && observed[0].first == 0
        && observed[0].second.stage == TransferStage::Downloading && observed[0].second.received == 0
        && observed[2].first == 1 && observed[2].second.stage == TransferStage::Downloading
        && observed[4].second.stage == TransferStage::Verifying && observed[4].second.speed == 0
        && observed[5].second.stage == TransferStage::Ready && observed[5].second.received == bytes.size()
        && observed.last().second.stage == TransferStage::Ready && observed.last().second.speed == 0,
        "batch file progress and verification transitions");
    if (!batch.staging) return 4;
    QFile::remove(batch.staging->filePath(b.targetFile + ".part"));
    expect(!commit(ctx,batch).isEmpty() && read(a.file)=="alpha" && read(b.file)=="beta"
        && !dir.exists(a.targetFile), "restore both after second rename failure");
    expect(commit(ctx,prepare(ctx,{b},mockDownload,cancel)).isEmpty(), "apply subset");
    expect(read(b.targetFile)==bytes && !dir.exists(b.file) && read(a.file)=="alpha"
        && read("local.jar")=="unidentified", "selected only, disabled stays disabled");
    QDir backups(root.filePath(".shadow-mod-backups"));
    const auto folders=backups.entryList(QDir::Dirs|QDir::NoDotAndDotDot);
    expect(folders.size()==1 && QFileInfo::exists(backups.filePath(folders.first()+"/B.jar.disabled.bak")), "backup");
    *cancel=true;
    expect(!commit(ctx,prepare(ctx,{a},mockDownload,cancel)).isEmpty() && read(a.file)=="alpha", "cancel safe");
    *cancel=false;
    bool reachedReady = false;
    const auto cancelled = prepare(ctx,{a},mockDownload,cancel,[&](qsizetype, const TransferProgress& progress) {
        if (progress.received > 0 && progress.stage == TransferStage::Downloading) *cancel = true;
        if (progress.stage == TransferStage::Ready) reachedReady = true;
    });
    expect(!reachedReady && !commit(ctx,cancelled).isEmpty() && read(a.file)=="alpha",
           "cancel during transfer preserves originals and never reports ready");
    *cancel=false;
    auto prepared=prepare(ctx,{a},mockDownload,cancel);
    ctx.inUse=true;
    expect(!commit(ctx,prepared).isEmpty() && read(a.file)=="alpha", "game started during download");
    std::printf("ModUpdatesTest checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
