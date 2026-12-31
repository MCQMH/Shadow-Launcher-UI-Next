// SPDX-License-Identifier: AGPL-3.0-or-later
#include "core/mod_updates.h"
#include "core/modpack/modpack_common.h"
#include "core/modpack/zip_archive.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>
#include <cstdio>

using namespace ShadowLauncher;
using namespace ShadowLauncher::ModUpdates;

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid() || !QDir(root.path()).mkdir("mods")) return 2;
    Context ctx{root.filePath("mods"), "1.21.1", "fabric", 4};
    QDir dir(ctx.dir);
    int failures = 0, checks = 0;
    auto expect = [&](bool ok, const char* label) {
        ++checks;
        if (!ok) { std::fprintf(stderr, "FAIL %s\n", label); ++failures; }
    };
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
    bool paginated = false, failSecondPage = false;
    int cfPages = 0;
    Fetch mock = [&](const QUrl& url, const QByteArray& body, qint64) -> QByteArray {
        const auto path = url.path();
        QJsonObject reply;
        if (path.endsWith("/version_files")) reply.insert(sha("alpha"),current);
        else if (path.endsWith("/version_files/update")) {
            const auto query = QJsonDocument::fromJson(body).object();
            expect(query["loaders"].toArray().contains(ctx.loader) &&
                   query["game_versions"].toArray().contains(ctx.mc), "request filters");
            reply.insert(sha("alpha"),next);
        } else if (path.contains("/fingerprints/")) {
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
            return corrupt && path=="/b.jar" ? QByteArray(bytes.size(),'x') : bytes;
        }
        return QJsonDocument(reply).toJson();
    };
    const auto scan = check(ctx,mock,true,cancel);
    expect(scan.updates.size()==2 && scan.unknown==1 && !scan.incomplete, "both providers");
    if (scan.updates.size()!=2) return 3;
    const auto a=scan.updates.first(), b=scan.updates.last();
    expect(a.source=="Modrinth" && b.source=="CurseForge" && b.targetFile=="B2.jar.disabled","source/state");
    paginated = true;
    cfPages = 0;
    const auto paged = check(ctx, mock, true, cancel);
    expect(cfPages == 2 && !paged.incomplete && paged.updates.size() == 2,
           "find release on second CurseForge page");
    if (paged.updates.size() == 2) {
        const auto candidate = paged.updates.last();
        expect(candidate.url == QUrl("https://mediafilez.forgecdn.net/b.jar"),
               "normalize CurseForge service domain");
        expect(prepare(ctx, {candidate}, mock, cancel).error.isEmpty(),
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
    corrupt=true;
    expect(!prepare(ctx,{a,b},mock,cancel).error.isEmpty() && read(a.file)=="alpha", "reject partial batch");
    corrupt=false;
    auto evil=a;evil.targetFile="../other.jar";
    expect(!prepare(ctx,{evil},mock,cancel).error.isEmpty(), "reject traversal");
    evil=a;evil.url=QUrl("https://example.invalid/file.jar");
    expect(!prepare(ctx,{evil},mock,cancel).error.isEmpty(), "reject foreign domain");
    write("A2.jar.disabled","existing");
    expect(!prepare(ctx,{a},mock,cancel).error.isEmpty(), "disabled collision");
    dir.remove("A2.jar.disabled");
    write(a.file,"external change");
    expect(!prepare(ctx,{a},mock,cancel).error.isEmpty(), "stale original");
    write(a.file,"alpha");
    auto batch=prepare(ctx,{a,b},mock,cancel);
    expect(batch.error.isEmpty(),"prepare");
    if (!batch.staging) return 4;
    QFile::remove(batch.staging->filePath(b.targetFile + ".part"));
    expect(!commit(ctx,batch).isEmpty() && read(a.file)=="alpha" && read(b.file)=="beta"
        && !dir.exists(a.targetFile), "restore both after second rename failure");
    expect(commit(ctx,prepare(ctx,{b},mock,cancel)).isEmpty(), "apply subset");
    expect(read(b.targetFile)==bytes && !dir.exists(b.file) && read(a.file)=="alpha"
        && read("local.jar")=="unidentified", "selected only, disabled stays disabled");
    QDir backups(root.filePath(".shadow-mod-backups"));
    const auto folders=backups.entryList(QDir::Dirs|QDir::NoDotAndDotDot);
    expect(folders.size()==1 && QFileInfo::exists(backups.filePath(folders.first()+"/B.jar.disabled.bak")), "backup");
    *cancel=true;
    expect(!commit(ctx,prepare(ctx,{a},mock,cancel)).isEmpty() && read(a.file)=="alpha", "cancel safe");
    *cancel=false;
    auto prepared=prepare(ctx,{a},mock,cancel);
    ctx.inUse=true;
    expect(!commit(ctx,prepared).isEmpty() && read(a.file)=="alpha", "game started during download");
    std::printf("ModUpdatesTest checks=%d failures=%d\n",checks,failures);
    return failures ? 1 : 0;
}
