#include "jobs.h"
#include "collections.h"

namespace music {
namespace {
bool terminal(const QString &s) { return s == "completed" || s == "failed" || s == "cancelled" || s == "interrupted"; }
QStringList baseDownloadArgs() { return {"--ignore-config", "--no-playlist", "--no-warnings", "--socket-timeout", "20", "--retries", "2", "--no-cache-dir"}; }
QString endpoint(const char *variable, const QString &fallback) { auto value = qEnvironmentVariable(variable); return value.isEmpty() ? fallback : value; }
// yt-dlp messages that usually mean the site changed and yt-dlp needs updating, not that the song is gone.
bool looksOutdated(const QString &text) {
    static const QStringList patterns{"Requested format is not available","nsig extraction failed","Signature extraction failed","Unable to extract",
        "Please update","please report this issue","HTTP Error 403","Sign in to confirm","n challenge","JavaScript runtime","No video formats found","Unsupported URL"};
    for (const auto &p : patterns) if (text.contains(p, Qt::CaseInsensitive)) return true;
    return false;
}
QString githubApi() { return endpoint("LOCALMUSIC_GITHUB_API_URL","https://api.github.com"); }
// Release downloads must be HTTPS unless a test endpoint replaced GitHub.
bool trustedDownload(const QUrl &url) { return url.scheme() == "https" || !qEnvironmentVariable("LOCALMUSIC_GITHUB_API_URL").isEmpty(); }
QString ytDlpAsset() {
#if defined(Q_OS_WIN)
    return "yt-dlp.exe";
#elif defined(Q_OS_MACOS)
    return "yt-dlp_macos";
#else
    return QSysInfo::currentCpuArchitecture() == "arm64" ? "yt-dlp_linux_aarch64" : "yt-dlp_linux";
#endif
}
bool needsMatch(const QString &provider) { return provider == "spotify" || provider == "apple"; }
QJsonObject objectFrom(const QByteArray &bytes) {
    QJsonParseError error; auto doc = QJsonDocument::fromJson(bytes,&error);
    require(error.error == QJsonParseError::NoError && doc.isObject(),"Tool returned invalid JSON","invalid_response"); return doc.object();
}
}
Jobs::Jobs(Library &library, QObject *parent) : QObject(parent), library_(library) {
    setManagedToolDirectory(QDir(library_.directory()).filePath("tools"));
    for (auto v : library_.rows("SELECT value FROM jobs")) {
        auto data = QJsonDocument::fromJson(v.toObject()["value"].toString().toUtf8()).object();
        if (data["state"] == "awaiting_confirmation") {
            // A refined search that was running when the app stopped has no result to wait for.
            auto items = data["items"].toArray();
            for (int i = 0; i < items.size(); ++i) if (items[i].toObject()["state"] == "searching") {
                auto item = items[i].toObject(); item["state"] = item["candidates"].toArray().isEmpty() ? "no_match" : "matched"; items[i] = item;
            }
            if (data.contains("items")) data["items"] = items;
            auto job = std::make_shared<Active>(); job->data = data; active_[data["id"].toString()] = job;
        } else if (!terminal(data["state"].toString())) {
            data["state"] = "interrupted";
            data["error"] = QJsonObject{{"code","interrupted"},{"message","Application stopped before this job finished; retry it explicitly"}};
            library_.saveJob(data);
        }
    }
}
Jobs::~Jobs() {
    for (auto job : active_) {
        *job->cancelled = true;
        if (job->reply) { job->reply->disconnect(this); job->reply->abort(); }
        if (job->process) { job->process->disconnect(this); job->process->kill(); job->process->waitForFinished(3000); }
    }
    for (auto process : findChildren<QProcess *>()) {
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) { process->kill(); process->waitForFinished(3000); }
    }
}
Jobs::Job Jobs::create(const QString &type, const QJsonObject &fields) {
    require(running() < 4,"Four jobs are already running; wait or cancel one","busy");
    auto job = std::make_shared<Active>(); job->data = fields;
    job->data["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    job->data["type"] = type; job->data["createdAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    active_[job->data["id"].toString()] = job; update(job,"queued"); return job;
}
int Jobs::running() const {
    int count = 0;
    for (const auto &job : active_) if (job->data["state"] != "awaiting_confirmation") ++count;
    return count;
}
Jobs::Job Jobs::find(const QString &id) {
    require(active_.contains(id),"Job is not active","invalid_state"); return active_[id];
}
void Jobs::update(Job job, const QString &state) {
    if (!state.isEmpty()) job->data["state"] = state;
    job->data["updatedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    library_.saveJob(job->data); emit changed(job->data);
    if (terminal(job->data["state"].toString())) active_.remove(job->data["id"].toString());
}
void Jobs::fail(Job job, const QString &code, const QString &message) {
    if (*job->cancelled) return;
    job->data["error"] = QJsonObject{{"code",code},{"message",message.left(4000)}}; update(job,"failed");
}
void Jobs::run(Job job, const QString &tool, const QStringList &args, int timeoutMs, std::function<void(QByteArray)> done, OnError onError) {
    if (*job->cancelled) return;
    QString executable = toolPath(tool);
    auto process = new QProcess(this); process->setProperty("jobId",job->data["id"].toString());
    job->process = process; job->output.clear(); job->error.clear();
    auto timeout = new QTimer(process); timeout->setSingleShot(true);
    auto completed = std::make_shared<bool>(false);
    connect(process,&QProcess::started,this,[job,process] { if (*job->cancelled) process->kill(); });
    auto handleError = [this,job,tool,onError](const Error &raw) {
        Error e = raw;
        if (tool == "yt-dlp" && e.code == "process_error" && looksOutdated(QString::fromUtf8(raw.what())))
            e = Error("downloader_outdated", QString::fromUtf8(raw.what()));
        if (onError) { onError(e); return; }
        if (job->data["type"] == "scan" && job->cursor > 0) {
            auto errors = job->data["errors"].toArray();
            if (errors.size() < 100) errors.append(QJsonObject{{"path",job->files[job->cursor-1]},{"message",QString::fromUtf8(e.what())}});
            job->data["errors"] = errors; job->data["failed"] = job->data["failed"].toInt()+1;
            update(job); QTimer::singleShot(0,this,[this,job] { scanNext(job); });
        } else fail(job,e.code,e.what());
    };
    connect(timeout,&QTimer::timeout,this,[job,process,completed,handleError] {
        if (*completed || *job->cancelled) return;
        *completed = true; process->kill();
        handleError(Error("timeout","External tool exceeded its time limit"));
    });
    connect(process,&QProcess::readyReadStandardOutput,this,[this,job,process,completed,handleError] {
        job->output += process->readAllStandardOutput();
        if (job->output.size() > 16 * 1024 * 1024 && !*completed) { *completed = true; process->kill(); handleError(Error("output_limit","Tool output exceeded 16 MiB")); return; }
        if (job->data["state"] == "downloading") {
            auto lines = job->output.split('\n');
            for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
                auto progress = QJsonDocument::fromJson(*it).object();
                if (!progress.contains("downloaded")) continue;
                job->data["downloadedBytes"] = progress["downloaded"];
                job->data["totalBytes"] = progress["total"];
                // Progress events are ephemeral (durable state is saved at stage boundaries) and throttled.
                if (!job->emitted.isValid() || job->emitted.elapsed() >= 200) { job->emitted.start(); emit changed(job->data); }
                break;
            }
        }
    });
    connect(process,&QProcess::readyReadStandardError,this,[job,process] { job->error += process->readAllStandardError(); job->error = job->error.right(8000); });
    connect(process,&QProcess::errorOccurred,this,[process,completed,timeout,handleError](QProcess::ProcessError error) {
        if (*completed || error != QProcess::FailedToStart) return;
        *completed = true; timeout->stop(); handleError(Error("process_error",process->errorString())); process->deleteLater();
    });
    connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[job,process,completed,timeout,done,handleError](int code,QProcess::ExitStatus status) {
        timeout->stop(); process->deleteLater();
        if (*completed || *job->cancelled || terminal(job->data["state"].toString())) return;
        *completed = true;
        job->output += process->readAllStandardOutput(); job->error += process->readAllStandardError();
        if (code != 0 || status != QProcess::NormalExit) { handleError(Error("process_error",job->error.isEmpty() ? "External tool failed" : QString::fromUtf8(job->error.right(4000)))); return; }
        try { done(job->output); } catch (const Error &e) { handleError(e); }
    });
    process->start(executable,args); timeout->start(timeoutMs);
}
void Jobs::probe(Job job, const QString &path, std::function<void(QJsonObject)> done, OnError onError) {
    run(job,"ffprobe",{"-v","error","-protocol_whitelist","file,pipe","-show_format","-show_streams","-of","json",path},30000,
        [path,done](QByteArray bytes) { done(probeMetadata(objectFrom(bytes),path)); }, onError);
}
void Jobs::get(Job job, const QUrl &url, std::function<void(QByteArray)> done, OnError onError) {
    if (*job->cancelled) return;
    QNetworkRequest request(url); request.setTransferTimeout(20000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader,"Mozilla/5.0 (X11; Linux x86_64) LocalMusic");
    auto reply = network_.get(request); job->reply = reply;
    connect(reply,&QNetworkReply::downloadProgress,reply,[reply](qint64 received,qint64) { if (received > 16*1024*1024) reply->abort(); });
    connect(reply,&QNetworkReply::finished,this,[this,job,reply,url,done,onError] {
        reply->deleteLater(); if (*job->cancelled) return;
        try {
            int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            require(status != 404,"Not found at " + url.host() + "; the link may be private or removed","not_found");
            require(reply->error() == QNetworkReply::NoError,"Request to " + url.host() + " failed: " + reply->errorString(),"provider_error");
            done(reply->readAll());
        } catch (const Error &e) { if (onError) onError(e); else fail(job,e.code,e.what()); }
    });
}
void Jobs::runSearch(Job job, const QJsonObject &item, std::function<void(QJsonArray)> done, OnError onError) {
    auto args = baseDownloadArgs(); args << "--flat-playlist" << "--dump-single-json" << "--skip-download" << "--" << "ytsearch5:" + searchQuery(item);
    run(job,"yt-dlp",args,90000,[item,done](QByteArray bytes) { done(rankCandidates(item,searchCandidates(objectFrom(bytes)))); }, onError);
}
void Jobs::fetchAudio(Job job, const QString &url, const QString &stage, std::function<void(QString)> done, OnError onError) {
    auto source = parseSource(url);
    require(source.kind == "track" && !needsMatch(source.provider),"Spotify and Apple Music audio cannot be downloaded; confirm a match first","confirmation_required");
    require(QDir().mkpath(stage),"Cannot create download staging directory","storage_error");
    auto args = baseDownloadArgs();
    args << "--format" << "bestaudio/best" << "--no-simulate" << "--write-info-json" << "--no-write-playlist-metafiles"
         << "--newline" << "--progress" << "--progress-template" << "download:{\"downloaded\":%(progress.downloaded_bytes)j,\"total\":%(progress.total_bytes,progress.total_bytes_estimate|0)j}"
         << "--print" << "after_move:{\"file\":%(filepath)j}" << "--output" << QDir(stage).filePath("audio.%(ext)s") << "--" << source.url;
    run(job,"yt-dlp",args,30*60*1000,[stage,done](QByteArray bytes) {
        QString path;
        for (auto line : bytes.split('\n')) { auto data = QJsonDocument::fromJson(line).object(); if (data["file"].isString()) path = data["file"].toString(); }
        path = canonicalFile(path);
        require(QFileInfo(path).absolutePath() == QFileInfo(stage).canonicalFilePath(),"Downloader returned a file outside its staging directory","invalid_response");
        done(path);
    }, onError);
}
void Jobs::storeAudio(Job job, const QString &path, const QString &sourceUrl, const QString &downloadUrl, const QJsonObject &sourceMetadata,
                      std::function<void(qint64)> done, OnError onError) {
    probe(job,path,[this,path,sourceUrl,downloadUrl,sourceMetadata,done](QJsonObject metadata) {
        QFile info(QDir(QFileInfo(path).absolutePath()).filePath("audio.info.json")); QJsonObject provider;
        if (info.open(QIODevice::ReadOnly)) provider = QJsonDocument::fromJson(info.read(16*1024*1024)).object();
        for (auto pair : {std::pair{"title","track"},{"artist","artist"},{"album","album"}}) {
            auto value = provider[pair.second].toString();
            if (value.isEmpty() && QString(pair.first) == "title") value = provider["title"].toString();
            if (value.isEmpty() && QString(pair.first) == "artist") value = provider["uploader"].toString();
            if (!value.isEmpty()) metadata[pair.first] = value;
        }
        // Metadata from the link the user pasted (Spotify/Apple) beats the matched video's; real audio duration always wins.
        for (auto it = sourceMetadata.begin(); it != sourceMetadata.end(); ++it)
            if (it.key() != "duration" && !it.value().isNull() && !(it.value().isString() && it.value().toString().isEmpty())) metadata[it.key()] = it.value();
        if (!metadata.contains("artworkUrl")) metadata["artworkUrl"] = provider["thumbnail"];
        metadata["sourceUrl"] = sourceUrl; metadata["downloadUrl"] = downloadUrl;
        auto destinationDir = QDir(library_.directory()).filePath("downloads"); require(QDir().mkpath(destinationDir),"Cannot create downloads directory","storage_error");
        auto hash = QCryptographicHash::hash(sourceUrl.toUtf8(),QCryptographicHash::Sha256).toHex();
        auto destination = QDir(destinationDir).filePath(QString::fromLatin1(hash) + "." + QFileInfo(path).suffix());
        require(!QFileInfo::exists(destination),"A destination file already exists; scan it or remove the orphan before retrying","file_exists");
        require(QFile::rename(path,destination),"Cannot move completed download into the library","storage_error");
        metadata["path"] = destination; qint64 id;
        try { id = library_.upsert(metadata); }
        catch (...) { QFile::rename(destination,path); throw; }
        QDir(QFileInfo(path).absolutePath()).removeRecursively();
        done(id);
    }, onError);
}
void Jobs::scan(Job job) {
    QFileInfo root(job->data["path"].toString());
    require(root.exists() && root.isReadable(),"Scan path is missing or unreadable","file_unavailable");
    auto path = root.canonicalFilePath(); job->data["path"] = path; update(job,"discovering");
    auto watcher = new QFutureWatcher<QStringList>(this); auto cancelled = job->cancelled;
    connect(watcher,&QFutureWatcher<QStringList>::finished,this,[this,job,watcher] {
        job->files = watcher->result(); watcher->deleteLater(); if (*job->cancelled) return;
        job->data["total"] = job->files.size(); job->data["processed"] = 0; job->data["imported"] = 0; job->data["skipped"] = 0; job->data["failed"] = 0;
        try { update(job,"scanning"); scanNext(job); } catch (const Error &e) { fail(job,e.code,e.what()); }
    });
    watcher->setFuture(QtConcurrent::run([path,cancelled] {
        const QSet<QString> extensions{"mp3","flac","wav","ogg","opus","m4a","aac","aiff","aif","wma","ape","alac","webm","mp4","mka"};
        if (QFileInfo(path).isFile()) return QStringList{path};
        QStringList files; QDirIterator it(path,QDir::Files|QDir::Readable|QDir::NoSymLinks,QDirIterator::Subdirectories);
        while (it.hasNext() && !*cancelled) { auto file = it.next(); if (extensions.contains(QFileInfo(file).suffix().toLower())) files.append(file); }
        files.sort(); return files;
    }));
}
void Jobs::scanNext(Job job) {
    if (*job->cancelled) return;
    if (job->cursor >= job->files.size()) {
        // Reconcile missing entries without removing playlists, likes, or history.
        const QString root = job->data["path"].toString();
        for (auto value : library_.rows("SELECT id,path,missing FROM tracks")) {
            auto row = value.toObject(); auto path = row["path"].toString();
            if (path == root || path.startsWith(root + '/')) {
                bool missing = !QFileInfo::exists(path);
                if (missing != (row["missing"].toInt() != 0)) library_.query("UPDATE tracks SET missing=? WHERE id=?",{missing,row["id"].toInteger()});
            }
        }
        update(job,"completed"); emit libraryChanged(); return;
    }
    const auto path = job->files[job->cursor++]; QFileInfo file(path);
    job->data["currentFile"] = path; job->data["processed"] = job->cursor;
    auto old = library_.rows("SELECT size,modified FROM tracks WHERE path=?",{file.canonicalFilePath()});
    if (!job->data["force"].toBool() && !old.isEmpty() && old[0].toObject()["size"].toInteger() == file.size() && old[0].toObject()["modified"].toInteger() == file.lastModified().toMSecsSinceEpoch()) {
        job->data["skipped"] = job->data["skipped"].toInt()+1;
        if (job->cursor % 100 == 0) update(job);
        QTimer::singleShot(0,this,[this,job] { try { scanNext(job); } catch (const Error &e) { fail(job,e.code,e.what()); } }); return;
    }
    probe(job,path,[this,job](QJsonObject metadata) {
        library_.upsert(metadata); job->data["imported"] = job->data["imported"].toInt()+1; update(job);
        QTimer::singleShot(0,this,[this,job] { try { scanNext(job); } catch (const Error &e) { fail(job,e.code,e.what()); } });
    });
}
void Jobs::resolve(Job job) {
    auto source = parseSource(job->data["url"].toString());
    if (!needsMatch(source.provider)) { download(job); return; }
    update(job,"resolving");
    auto found = [this,job](QJsonObject metadata) { job->data["metadata"] = metadata; search(job); };
    if (source.provider == "apple") {
        QUrl url(endpoint("LOCALMUSIC_ITUNES_URL","https://itunes.apple.com/lookup"));
        url.setQuery(QUrlQuery{{"id",source.id},{"entity","song"},{"country",source.country}});
        get(job,url,[found,country = source.country](QByteArray bytes) {
            auto item = parseItunesLookup(bytes,country)["items"].toArray()[0].toObject();
            item.remove("sourceUrl"); item["metadataQuality"] = "itunes"; found(item);
        });
        return;
    }
    const auto token = qEnvironmentVariable("LOCALMUSIC_SPOTIFY_TOKEN");
    if (!token.isEmpty()) {
        QNetworkRequest request(QUrl("https://api.spotify.com/v1/tracks/" + source.id)); request.setTransferTimeout(20000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
        request.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        auto reply = network_.get(request); job->reply = reply;
        connect(reply,&QNetworkReply::finished,this,[this,job,reply,found] {
            reply->deleteLater(); if (*job->cancelled) return;
            try {
                require(reply->error() == QNetworkReply::NoError, "Spotify metadata request failed: " + reply->errorString(),"provider_error");
                auto data = objectFrom(reply->readAll());
                QStringList artists; for (auto a : data["artists"].toArray()) artists << a.toObject()["name"].toString();
                auto album = data["album"].toObject(); auto images = album["images"].toArray();
                found({{"title",requiredString(data,"name")},{"artist",artists.join(", ")},{"album",album["name"]},{"duration",data["duration_ms"].toDouble()/1000.0},
                       {"date",album["release_date"]},{"trackNumber",QString::number(data["track_number"].toInt())},{"metadataQuality","spotify_api"},
                       {"artworkUrl",images.isEmpty() ? QJsonValue() : images[0].toObject()["url"]}});
            } catch (const Error &e) { fail(job,e.code,e.what()); }
        });
        return;
    }
    // Without a token: the public embed page gives title, artists and duration; oEmbed (title only) is the fallback.
    auto embed = QUrl(endpoint("LOCALMUSIC_SPOTIFY_EMBED_URL","https://open.spotify.com/embed") + "/track/" + source.id);
    get(job,embed,[found](QByteArray bytes) { found(spotifyTrackMetadata(bytes)); }, [this,job,found,source](const Error &) {
        QUrl url(endpoint("LOCALMUSIC_SPOTIFY_OEMBED_URL","https://open.spotify.com/oembed")); url.setQuery(QUrlQuery{{"url",source.url}});
        get(job,url,[found](QByteArray bytes) {
            auto data = objectFrom(bytes);
            found({{"title",requiredString(data,"title")},{"artworkUrl",data["thumbnail_url"]},{"metadataQuality","title_only"}});
        });
    });
}
void Jobs::search(Job job) {
    update(job,"searching"); auto item = job->data["metadata"].toObject();
    if (job->data["query"].isString()) item["query"] = job->data["query"];
    runSearch(job,item,[this,job](QJsonArray ranked) {
        require(!ranked.isEmpty(),"No matching candidates found","no_matches");
        job->data["candidates"] = ranked; job->data["confidence"] = matchConfidence(ranked); update(job,"awaiting_confirmation");
    });
}
void Jobs::download(Job job) {
    auto sourceUrl = job->data["url"].toString(), url = job->data["selectedUrl"].toString(sourceUrl);
    auto existing = library_.rows("SELECT id,path FROM tracks WHERE source_url=?",{sourceUrl});
    if (!existing.isEmpty()) {
        auto row = existing[0].toObject();
        require(QFileInfo::exists(row["path"].toString()),"An imported track has a missing file; remove its library entry before importing again","file_unavailable");
        job->data["trackId"] = row["id"]; job->data["duplicate"] = true; update(job,"completed"); return;
    }
    auto stage = QDir(library_.directory()).filePath("staging/" + job->data["id"].toString());
    update(job,"downloading");
    fetchAudio(job,url,stage,[this,job,sourceUrl,url](QString path) {
        update(job,"indexing");
        storeAudio(job,path,sourceUrl,url,job->data["metadata"].toObject(),[this,job](qint64 id) {
            job->data["trackId"] = id; update(job,"completed"); emit libraryChanged();
        });
    });
}
void Jobs::setItem(Job job, int index, const QJsonObject &fields, bool save) {
    auto items = job->data["items"].toArray(); auto item = items[index].toObject();
    for (auto it = fields.begin(); it != fields.end(); ++it) { if (it.value().isNull()) item.remove(it.key()); else item[it.key()] = it.value(); }
    items[index] = item; job->data["items"] = items;
    if (save) update(job); else emit changed(job->data);
}
void Jobs::resolveCollection(Job job, const Source &source) {
    update(job,"resolving");
    if (source.provider == "spotify") {
        auto url = QUrl(endpoint("LOCALMUSIC_SPOTIFY_EMBED_URL","https://open.spotify.com/embed") + "/" + source.kind + "/" + source.id);
        get(job,url,[this,job](QByteArray bytes) { listed(job,parseSpotifyEmbed(bytes)); });
    } else if (source.provider == "apple") {
        QUrl url(endpoint("LOCALMUSIC_ITUNES_URL","https://itunes.apple.com/lookup"));
        url.setQuery(QUrlQuery{{"id",source.id},{"entity","song"},{"limit","300"},{"country",source.country}});
        get(job,url,[this,job,country = source.country](QByteArray bytes) { listed(job,parseItunesLookup(bytes,country)); });
    } else {
        QStringList args{"--ignore-config","--yes-playlist","--no-warnings","--socket-timeout","20","--retries","2","--no-cache-dir",
                         "--flat-playlist","--dump-single-json","--playlist-end",QString::number(kMaxCollectionItems + 1),"--",source.url};
        run(job,"yt-dlp",args,180000,[this,job,provider = source.provider](QByteArray bytes) { listed(job,parseFlatPlaylist(bytes,provider)); });
    }
}
void Jobs::listed(Job job, QJsonObject collection) {
    if (*job->cancelled) return;
    const bool match = needsMatch(job->data["provider"].toString());
    QJsonArray items; bool partial = collection["partial"].toBool();
    for (const auto &v : collection["items"].toArray()) {
        if (items.size() >= kMaxCollectionItems) { partial = true; break; }
        auto item = v.toObject();
        auto existing = library_.rows("SELECT id,path FROM tracks WHERE source_url=?",{item["sourceUrl"].toString()});
        if (!existing.isEmpty() && QFileInfo::exists(existing[0].toObject()["path"].toString())) {
            item["state"] = "in_library"; item["trackId"] = existing[0].toObject()["id"]; item["selected"] = false;
        } else { item["state"] = match ? "pending" : "ready"; item["selected"] = !match; }
        items.append(item);
    }
    for (auto key : {"name","artist","artworkUrl"}) job->data[key] = collection[key];
    job->data["partial"] = partial; job->data["items"] = items; job->data["total"] = items.size();
    if (match) { update(job,"matching"); matchNext(job); }
    else update(job,"awaiting_confirmation");
}
void Jobs::matchNext(Job job) {
    if (*job->cancelled) return;
    auto items = job->data["items"].toArray(); int index = -1;
    for (int i = 0; i < items.size(); ++i) if (items[i].toObject()["state"] == "pending") { index = i; break; }
    if (index < 0) { update(job,"awaiting_confirmation"); return; }
    job->data["current"] = index; setItem(job,index,{{"state","searching"}},false);
    auto next = [this,job] { QTimer::singleShot(0,this,[this,job] { matchNext(job); }); };
    runSearch(job,items[index].toObject(),[this,job,index,next](QJsonArray ranked) {
        QJsonArray top; for (int i = 0; i < std::min<qsizetype>(3,ranked.size()); ++i) top.append(ranked[i]);
        auto confidence = matchConfidence(top);
        // Only clear matches start selected; the user still confirms the whole list before anything downloads.
        setItem(job,index,{{"state",top.isEmpty() ? "no_match" : "matched"},{"candidates",top},{"confidence",confidence},
                           {"selectedId",top.isEmpty() ? QJsonValue() : top[0].toObject()["id"]},{"selected",confidence == "high"}},false);
        next();
    }, [this,job,index,next](const Error &e) {
        // A broken yt-dlp fails every search the same way: stop instead of repeating it for each song.
        if (e.code == "downloader_outdated" || e.code == "missing_dependency") { fail(job,e.code,e.what()); return; }
        setItem(job,index,{{"state","no_match"},{"candidates",QJsonArray()},{"selected",false},{"error",QJsonObject{{"code",e.code},{"message",QString::fromUtf8(e.what()).left(1000)}}}},false);
        next();
    });
}
void Jobs::downloadNext(Job job) {
    if (*job->cancelled) return;
    auto items = job->data["items"].toArray(); int index = -1;
    for (int i = 0; i < items.size(); ++i) if (items[i].toObject()["state"] == "queued") { index = i; break; }
    if (index < 0) {
        int completed = 0, failed = 0;
        for (const auto &v : items) { auto s = v.toObject()["state"].toString(); if (s == "completed" || s == "duplicate") ++completed; else if (s == "failed") ++failed; }
        job->data["completedCount"] = completed; job->data["failedCount"] = failed; job->data.remove("current");
        update(job,"completed"); return;
    }
    auto item = items[index].toObject();
    const auto sourceUrl = item["sourceUrl"].toString(), url = item["downloadUrl"].toString(sourceUrl);
    auto next = [this,job] { QTimer::singleShot(0,this,[this,job] { downloadNext(job); }); };
    auto failed = [this,job,index,next](const Error &e) {
        setItem(job,index,{{"state","failed"},{"error",QJsonObject{{"code",e.code},{"message",QString::fromUtf8(e.what()).left(1000)}}}});
        next();
    };
    try {
        auto existing = library_.rows("SELECT id,path FROM tracks WHERE source_url=?",{sourceUrl});
        if (!existing.isEmpty() && QFileInfo::exists(existing[0].toObject()["path"].toString())) {
            setItem(job,index,{{"state","duplicate"},{"trackId",existing[0].toObject()["id"]}}); next(); return;
        }
        QJsonObject metadata;
        if (needsMatch(job->data["provider"].toString())) {
            for (auto key : {"title","artist","album","date","trackNumber","artworkUrl"}) if (item.contains(key)) metadata[key] = item[key];
            metadata["metadataQuality"] = job->data["provider"].toString() == "apple" ? "itunes" : "spotify_embed";
        } else if (job->data["kind"] == "album") metadata["album"] = job->data["name"];
        job->data["current"] = index; job->data["downloadedBytes"] = 0; job->data["totalBytes"] = 0;
        setItem(job,index,{{"state","downloading"}});
        auto stage = QDir(library_.directory()).filePath("staging/" + job->data["id"].toString() + "/" + QString::number(index));
        fetchAudio(job,url,stage,[this,job,index,sourceUrl,url,metadata,next,failed](QString path) {
            setItem(job,index,{{"state","indexing"}},false);
            storeAudio(job,path,sourceUrl,url,metadata,[this,job,index,next](qint64 id) {
                setItem(job,index,{{"state","completed"},{"trackId",id}}); emit libraryChanged(); next();
            }, failed);
        }, failed);
    } catch (const Error &e) { failed(e); }
}
void Jobs::checkTools(Job job, const QString &repository) {
    update(job,"resolving");
    auto location = locateTool("yt-dlp");
    job->data["ytDlp"] = QJsonObject{{"source",location.source},{"path",location.path},{"canUpdate",location.source != "override"}};
    job->data["deno"] = !QStandardPaths::findExecutable("deno").isEmpty();
    auto setTool = [job](const QString &key, const QJsonValue &value) { auto tool = job->data["ytDlp"].toObject(); tool[key] = value; job->data["ytDlp"] = tool; };
    auto finish = [this,job,setTool] {
        auto tool = job->data["ytDlp"].toObject();
        auto installed = tool["installed"].toString(), latest = tool["latest"].toString();
        setTool("outdated", !installed.isEmpty() && !latest.isEmpty() && compareVersions(installed,latest) < 0);
        update(job,"completed");
    };
    auto app = [this,job,repository,finish] {
        static const QRegularExpression valid("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
        if (!valid.match(repository).hasMatch()) { finish(); return; }
        get(job,QUrl(githubApi() + "/repos/" + repository + "/releases/latest"),[job,finish](QByteArray bytes) {
            auto release = objectFrom(bytes); auto url = release["html_url"].toString();
            if (url.startsWith("https://github.com/") || !qEnvironmentVariable("LOCALMUSIC_GITHUB_API_URL").isEmpty())
                job->data["app"] = QJsonObject{{"latest",release["tag_name"]},{"name",release["name"]},{"url",url},{"publishedAt",release["published_at"]}};
            finish();
        }, [finish](const Error &) { finish(); });   // no releases yet, offline, or rate limited
    };
    auto latest = [this,job,setTool,app] {
        get(job,QUrl(githubApi() + "/repos/yt-dlp/yt-dlp/releases/latest"),[setTool,app](QByteArray bytes) {
            setTool("latest",objectFrom(bytes)["tag_name"].toString()); app();
        }, [setTool,app](const Error &e) { setTool("latestError",QString::fromUtf8(e.what())); app(); });
    };
    if (location.source == "missing") { latest(); return; }
    run(job,"yt-dlp",{"--version"},30000,[setTool,latest](QByteArray bytes) {
        setTool("installed",QString::fromUtf8(bytes).trimmed().section('\n',0,0)); latest();
    }, [setTool,latest](const Error &e) { setTool("error",QString::fromUtf8(e.what()).left(500)); latest(); });
}
void Jobs::saveTo(Job job, const QUrl &url, const QString &path, std::function<void()> done) {
    require(trustedDownload(url),"Refusing a non-HTTPS download","invalid_response");
    auto file = std::make_shared<QFile>(path);
    require(file->open(QIODevice::WriteOnly | QIODevice::Truncate),"Cannot write " + path,"storage_error");
    QNetworkRequest request(url); request.setTransferTimeout(60000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader,"LocalMusic");
    auto reply = network_.get(request); job->reply = reply;
    connect(reply,&QNetworkReply::readyRead,this,[reply,file] { file->write(reply->readAll()); });
    connect(reply,&QNetworkReply::downloadProgress,this,[this,job,reply](qint64 received,qint64 total) {
        if (received > 400LL*1024*1024) { reply->abort(); return; }
        job->data["downloadedBytes"] = received; job->data["totalBytes"] = total > 0 ? QJsonValue(total) : QJsonValue();
        if (!job->emitted.isValid() || job->emitted.elapsed() >= 200) { job->emitted.start(); emit changed(job->data); }
    });
    connect(reply,&QNetworkReply::finished,this,[this,job,reply,file,path,done] {
        reply->deleteLater(); file->write(reply->readAll()); file->close();
        if (*job->cancelled) { QFile::remove(path); return; }
        try {
            require(reply->error() == QNetworkReply::NoError,"Download failed: " + reply->errorString(),"provider_error");
            done();
        } catch (const Error &e) { QFile::remove(path); fail(job,e.code,e.what()); }
    });
}
void Jobs::updateYtDlp(Job job) {
    update(job,"resolving");
    get(job,QUrl(githubApi() + "/repos/yt-dlp/yt-dlp/releases/latest"),[this,job](QByteArray bytes) {
        auto release = objectFrom(bytes); QUrl binary, sums;
        for (const auto &v : release["assets"].toArray()) {
            auto asset = v.toObject(); auto name = asset["name"].toString();
            if (name == ytDlpAsset()) binary = QUrl(asset["browser_download_url"].toString());
            if (name == "SHA2-256SUMS") sums = QUrl(asset["browser_download_url"].toString());
        }
        require(binary.isValid() && sums.isValid(),"The latest yt-dlp release has no " + ytDlpAsset() + " download","invalid_response");
        job->data["latest"] = release["tag_name"];
        get(job,sums,[this,job,binary](QByteArray list) {
            // "SHA2-256SUMS" lines: "<hex>  <file name>". The binary must match before it replaces anything.
            QString expected;
            for (const auto &line : QString::fromUtf8(list).split('\n')) {
                auto parts = line.simplified().split(' ');
                if (parts.size() == 2 && parts[1] == ytDlpAsset()) expected = parts[0].toLower();
            }
            require(QRegularExpression("^[0-9a-f]{64}$").match(expected).hasMatch(),"The yt-dlp checksum list has no entry for " + ytDlpAsset(),"invalid_response");
            auto target = managedToolPath("yt-dlp");
            require(QDir().mkpath(QFileInfo(target).absolutePath()),"Cannot create the tools folder","storage_error");
            auto partial = target + ".download";
            update(job,"downloading");
            saveTo(job,binary,partial,[this,job,target,partial,expected] {
                QFile file(partial); require(file.open(QIODevice::ReadOnly),"Cannot read the downloaded yt-dlp","storage_error");
                QCryptographicHash hash(QCryptographicHash::Sha256); hash.addData(&file); file.close();
                require(QString::fromLatin1(hash.result().toHex()) == expected,"The downloaded yt-dlp did not match its published checksum; nothing was changed","checksum_mismatch");
                QFile::setPermissions(partial,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner|QFile::ReadGroup|QFile::ExeGroup|QFile::ReadOther|QFile::ExeOther);
                if (QFileInfo::exists(target)) require(QFile::remove(target),"The current yt-dlp is in use; finish other imports and try again","busy");
                require(QFile::rename(partial,target),"Cannot install the new yt-dlp","storage_error");
                job->data["path"] = target; update(job,"indexing");
                run(job,"yt-dlp",{"--version"},30000,[this,job](QByteArray version) {
                    job->data["installed"] = QString::fromUtf8(version).trimmed().section('\n',0,0); update(job,"completed");
                });
            });
        });
    });
}
QJsonValue Jobs::call(const QString &method, const QJsonObject &p) {
    if (method == "jobs.clear") {
        auto id = requiredString(p,"id"); auto job = library_.job(id);
        require(terminal(job["state"].toString()),"Cancel the active job before clearing it","invalid_state");
        for (auto process : findChildren<QProcess *>())
            require(process->property("jobId").toString() != id || process->state() == QProcess::NotRunning,"Job process is still shutting down; try again shortly","busy");
        // Only UUID-named staging directories created by this application are removable.
        if (!QUuid(id).isNull()) {
            auto path = QDir(library_.directory()).filePath("staging/"+id);
            if (QFileInfo::exists(path)) require(QDir(path).removeRecursively(),"Cannot remove staging files","storage_error");
        }
        library_.query("DELETE FROM jobs WHERE id=?",{id}); return true;
    }
    if (method == "jobs.list") {
        QJsonArray result; for (auto v : library_.rows("SELECT value FROM jobs ORDER BY rowid DESC LIMIT 200")) result.append(QJsonDocument::fromJson(v.toObject()["value"].toString().toUtf8()).object()); return result;
    }
    if (method == "jobs.get") { auto id = requiredString(p,"id"); return active_.contains(id) ? active_[id]->data : library_.job(id); }
    if (method == "jobs.cancel") {
        auto job = find(requiredString(p,"id")); *job->cancelled = true;
        if (job->reply) job->reply->abort();
        if (job->process) job->process->kill();
        update(job,"cancelled"); return job->data;
    }
    if (method == "jobs.retry") {
        auto old = library_.job(requiredString(p,"id")); bool partlyFailed = old["type"] == "collection" && old["failedCount"].toInt() > 0;
        require(terminal(old["state"].toString()) && (old["state"] != "completed" || partlyFailed),"Only unsuccessful jobs can be retried");
        if (old["type"] == "tools") return call(old["action"] == "update" ? "tools.update" : "tools.check",{});
        if (old["type"] == "scan") return call("library.scan",{{"path",old["path"]},{"force",old["force"]}});
        if (old["type"] == "artwork") return call("library.artwork",{{"id",old["trackId"]}});
        // Retrying Spotify/Apple/collections deliberately requires a fresh confirmation.
        return call("imports.add",{{"url",old["url"]}});
    }
    if (method == "library.scan") {
        toolPath("ffprobe"); auto path = requiredString(p,"path"); require(QFileInfo(path).exists(),"Scan path does not exist","file_unavailable");
        auto job = create("scan",{{"path",path},{"force",p["force"].toBool()}});
        try { scan(job); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    if (method == "library.artwork") {
        // Embedded artwork is preferred. Imports usually have none, so their source's cover
        // (YouTube/SoundCloud thumbnail, Spotify or Apple cover) is downloaded once and cached.
        auto id = requiredId(p); auto row = library_.track(id); auto metadata = row["metadata"].toObject();
        bool embedded = metadata["hasEmbeddedArtwork"].toBool();
        QUrl remote(metadata["artworkUrl"].toString());
        bool testFile = remote.isLocalFile() && qEnvironmentVariableIsSet("LOCALMUSIC_TEST_ARTWORK_FILES");
        require(embedded || (remote.scheme() == "https" && !remote.host().isEmpty()) || testFile,"This track has no artwork","not_found");
        toolPath("ffmpeg");
        auto cache = QDir(library_.directory()).filePath("artwork"); require(QDir().mkpath(cache),"Cannot create artwork cache","storage_error");
        QString path, name;
        if (embedded) { path = canonicalFile(row["path"].toString()); name = QString::number(QFileInfo(path).lastModified().toMSecsSinceEpoch()); }
        else name = "r" + QString::fromLatin1(QCryptographicHash::hash(remote.toEncoded(),QCryptographicHash::Sha1).toHex().left(16));
        auto destination = QDir(cache).filePath(QString::number(id)+"-"+name+".png");
        auto job = create("artwork",{{"trackId",id}});
        if (QFileInfo::exists(destination)) { job->data["path"] = destination; update(job,"completed"); return job->data; }
        update(job,embedded ? "extracting" : "downloading");
        auto temp = destination + "." + job->data["id"].toString() + ".png";
        auto finish = [this,job,destination,temp](QByteArray) {
            require(QFileInfo(temp).size() > 0,"No artwork was extracted","invalid_media");
            if (QFileInfo::exists(destination)) QFile::remove(temp);
            else require(QFile::rename(temp,destination),"Cannot finalize artwork cache","storage_error");
            job->data["path"] = destination; update(job,"completed");
        };
        try {
            if (embedded) {
                auto stream = metadata["artworkStreamIndex"].toInt(-1);
                require(stream >= 0,"Artwork stream index is missing; rescan this file","invalid_media");
                run(job,"ffmpeg",{"-nostdin","-v","error","-protocol_whitelist","file,pipe","-i",path,"-map","0:"+QString::number(stream),"-frames:v","1","-update","1","-y",temp},30000,finish);
            } else {
                // Covers are shown square. YouTube's 4:3 sizes (hqdefault, sddefault) letterbox a 16:9
                // frame, so they are cropped to the middle of the picture rather than of the bars.
                static const QRegularExpression letterboxed("/(hq|sd)default\\.|/0\\.jpg$");
                bool bars = remote.host().endsWith("ytimg.com") && letterboxed.match(remote.path()).hasMatch();
                auto side = bars ? QString("ih*3/4") : QString("min(iw,ih)");
                auto filter = "crop='" + side + "':'" + side + "',scale='min(640,iw)':-2";
                auto downloaded = temp + ".img";
                auto convert = [this,job,downloaded,temp,filter,finish](QByteArray bytes) {
                    require(!bytes.isEmpty(),"The cover image is empty","invalid_media");
                    QFile file(downloaded);
                    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),"Cannot write artwork cache","storage_error");
                    file.close();
                    run(job,"ffmpeg",{"-nostdin","-v","error","-protocol_whitelist","file","-i",downloaded,"-vf",filter,"-frames:v","1","-update","1","-y",temp},30000,
                        [downloaded,finish](QByteArray out) { QFile::remove(downloaded); finish(out); },
                        [this,job,downloaded](const Error &e) { QFile::remove(downloaded); fail(job,e.code,e.what()); });
                };
                if (testFile) { QFile file(remote.toLocalFile()); require(file.open(QIODevice::ReadOnly),"Cannot read artwork","not_found"); convert(file.readAll()); }
                else get(job,remote,convert);
            }
        } catch (const Error &e) { fail(job,e.code,e.what()); }
        return job->data;
    }
    if (method == "imports.add") {
        toolPath("yt-dlp"); toolPath("ffprobe"); auto source = parseSource(requiredString(p,"url"));
        for (auto job : active_) if (job->data["url"] == source.url) return job->data;
        if (source.kind != "track") {
            auto job = create("collection",{{"url",source.url},{"provider",source.provider},{"kind",source.kind}});
            try { resolveCollection(job,source); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
        }
        auto job = create("import",{{"url",source.url},{"provider",source.provider}});
        try { resolve(job); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    if (method == "imports.confirm") {
        auto job = find(requiredString(p,"id")); require(job->data["state"] == "awaiting_confirmation","Job is not awaiting confirmation","invalid_state");
        require(job->data["type"] == "import","Use imports.confirmCollection for playlists and albums","invalid_state");
        require(running() < 4,"Four jobs are already running","busy");
        auto id = requiredString(p,"candidateId"); QString url;
        for (auto v : job->data["candidates"].toArray()) if (v.toObject()["id"] == id) url = v.toObject()["url"].toString();
        require(!url.isEmpty(),"Choose a candidate returned by this job");
        job->data["selectedUrl"] = url;
        try { download(job); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    if (method == "imports.search") {
        auto job = find(requiredString(p,"id")); require(job->data["state"] == "awaiting_confirmation","Job is not awaiting confirmation","invalid_state");
        require(job->data["type"] == "import","Use imports.searchItem for playlists and albums","invalid_state");
        require(running() < 4,"Four jobs are already running","busy");
        auto query = requiredString(p,"query"); require(query.size() <= 300,"Search query too long"); job->data["query"] = query;
        try { search(job); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    if (method == "imports.confirmCollection") {
        auto job = find(requiredString(p,"id"));
        require(job->data["type"] == "collection" && job->data["state"] == "awaiting_confirmation","Job is not awaiting confirmation","invalid_state");
        require(!job->process || job->process->state() == QProcess::NotRunning,"Wait for the search to finish","busy");
        require(running() < 4,"Four jobs are already running","busy");
        require(p["selections"].isArray() && !p["selections"].toArray().isEmpty(),"Select at least one song");
        const bool match = needsMatch(job->data["provider"].toString());
        auto items = job->data["items"].toArray(); QSet<int> chosen;
        for (const auto &v : p["selections"].toArray()) {
            auto selection = v.toObject(); double n = selection["index"].toDouble(-1);
            require(n >= 0 && n < items.size() && std::floor(n) == n,"selections[].index is out of range");
            int index = int(n); require(!chosen.contains(index),"A song was selected twice"); chosen.insert(index);
            auto item = items[index].toObject(); auto state = item["state"].toString();
            require(state != "in_library" && state != "searching","\"" + item["title"].toString() + "\" cannot be selected","invalid_state");
            if (match) {
                // Spotify/Apple songs download only from a candidate this job showed the user.
                auto id = selection["candidateId"].toString(); QString url;
                for (const auto &c : item["candidates"].toArray()) if (c.toObject()["id"] == id) url = c.toObject()["url"].toString();
                require(!url.isEmpty(),"Choose a match for \"" + item["title"].toString() + "\"");
                item["selectedId"] = id; item["downloadUrl"] = url;
            }
            item["state"] = "queued"; item["selected"] = true; item.remove("error"); items[index] = item;
        }
        for (int i = 0; i < items.size(); ++i) if (!chosen.contains(i) && items[i].toObject()["state"] != "in_library") {
            auto item = items[i].toObject(); item["state"] = "skipped"; item["selected"] = false; items[i] = item;
        }
        job->data["items"] = items; update(job,"downloading");
        downloadNext(job); return job->data;
    }
    if (method == "imports.searchItem") {
        auto job = find(requiredString(p,"id"));
        require(job->data["type"] == "collection" && job->data["state"] == "awaiting_confirmation","Job is not awaiting confirmation","invalid_state");
        require(needsMatch(job->data["provider"].toString()),"Songs in this playlist need no match","invalid_state");
        require(!job->process || job->process->state() == QProcess::NotRunning,"Another search is running for this import","busy");
        auto items = job->data["items"].toArray(); double n = p["index"].toDouble(-1);
        require(n >= 0 && n < items.size() && std::floor(n) == n,"index is out of range"); int index = int(n);
        require(items[index].toObject()["state"] != "in_library","This song is already in your library","invalid_state");
        auto query = requiredString(p,"query"); require(query.size() <= 300,"Search query too long");
        auto item = items[index].toObject(); item["query"] = query;
        setItem(job,index,{{"state","searching"},{"query",query},{"error",QJsonValue()}});
        runSearch(job,item,[this,job,index](QJsonArray ranked) {
            QJsonArray top; for (int i = 0; i < std::min<qsizetype>(3,ranked.size()); ++i) top.append(ranked[i]);
            setItem(job,index,{{"state",top.isEmpty() ? "no_match" : "matched"},{"candidates",top},{"confidence",matchConfidence(top)},
                               {"selectedId",top.isEmpty() ? QJsonValue() : top[0].toObject()["id"]},{"selected",!top.isEmpty()}});
        }, [this,job,index](const Error &e) {
            setItem(job,index,{{"state","no_match"},{"candidates",QJsonArray()},{"selected",false},{"error",QJsonObject{{"code",e.code},{"message",QString::fromUtf8(e.what()).left(1000)}}}});
        });
        return job->data;
    }
    if (method == "tools.check") {
        auto repository = p["repository"].toString().trimmed(); require(repository.size() <= 200,"repository is too long");
        auto job = create("tools",{{"action","check"}});
        try { checkTools(job,repository); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    if (method == "tools.update") {
        for (auto job : active_) if (job->data["type"] == "tools" && job->data["action"] == "update") return job->data;
        require(locateTool("yt-dlp").source != "override","yt-dlp is set by LOCALMUSIC_YT_DLP; update that copy yourself","invalid_state");
        auto job = create("tools",{{"action","update"}});
        try { updateYtDlp(job); } catch (const Error &e) { fail(job,e.code,e.what()); } return job->data;
    }
    throw Error("unknown_method","Unknown method: " + method);
}
}
