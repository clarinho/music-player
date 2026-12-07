#include "library.h"

namespace music {
Library::Library(const QString &directory) : connection_(QUuid::createUuid().toString()), directory_(directory) {
    require(QDir().mkpath(directory), "Cannot create data directory", "storage_error");
    db_ = QSqlDatabase::addDatabase("QSQLITE", connection_);
    db_.setDatabaseName(QDir(directory).filePath("library.sqlite3"));
    require(db_.open(), db_.lastError().text(), "storage_error");
    query("PRAGMA foreign_keys=ON"); query("PRAGMA journal_mode=WAL"); query("PRAGMA busy_timeout=3000");
    auto version = query("PRAGMA user_version"); version.next();
    require(version.value(0).toInt() <= 1, "Database is newer than this application", "storage_error");
    query("CREATE TABLE IF NOT EXISTS tracks(id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, title TEXT NOT NULL, artist TEXT NOT NULL DEFAULT '', album TEXT NOT NULL DEFAULT '', duration REAL NOT NULL, metadata TEXT NOT NULL, liked INTEGER NOT NULL DEFAULT 0, missing INTEGER NOT NULL DEFAULT 0, play_count INTEGER NOT NULL DEFAULT 0, last_played TEXT, added_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, size INTEGER NOT NULL, modified INTEGER NOT NULL, source_url TEXT UNIQUE)");
    query("CREATE INDEX IF NOT EXISTS tracks_artist ON tracks(artist COLLATE NOCASE)");
    query("CREATE INDEX IF NOT EXISTS tracks_album ON tracks(album COLLATE NOCASE)");
    query("CREATE TABLE IF NOT EXISTS playlists(id INTEGER PRIMARY KEY, name TEXT NOT NULL, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)");
    query("CREATE TABLE IF NOT EXISTS playlist_tracks(playlist_id INTEGER REFERENCES playlists(id) ON DELETE CASCADE, position INTEGER NOT NULL, track_id INTEGER REFERENCES tracks(id) ON DELETE CASCADE, PRIMARY KEY(playlist_id,position))");
    query("CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT NOT NULL)");
    query("CREATE TABLE IF NOT EXISTS jobs(id TEXT PRIMARY KEY, value TEXT NOT NULL)");
    query("PRAGMA user_version=1");
}
Library::~Library() { db_.close(); db_ = {}; QSqlDatabase::removeDatabase(connection_); }
QSqlQuery Library::query(const QString &sql, const QVariantList &args) const {
    QSqlQuery q(db_);
    require(q.prepare(sql), q.lastError().text(), "storage_error");
    for (const auto &v : args) q.addBindValue(v);
    require(q.exec(), q.lastError().text(), "storage_error");
    return q;
}
QJsonArray Library::rows(const QString &sql, const QVariantList &args) const {
    auto q = query(sql, args); QJsonArray result;
    auto record = q.record();
    while (q.next()) {
        QJsonObject row;
        for (int i = 0; i < record.count(); ++i) row[record.fieldName(i)] = QJsonValue::fromVariant(q.value(i));
        if (row.contains("metadata")) row["metadata"] = QJsonDocument::fromJson(row["metadata"].toString().toUtf8()).object();
        result.append(row);
    }
    return result;
}
QJsonObject Library::track(qint64 id) const {
    auto result = rows("SELECT * FROM tracks WHERE id=?", {id});
    require(!result.isEmpty(), "Track not found", "not_found"); return result[0].toObject();
}
qint64 Library::upsert(const QJsonObject &m) {
    auto path = canonicalFile(requiredString(m, "path")); QFileInfo f(path);
    require(m["duration"].toDouble() > 0, "Invalid duration");
    auto source = m["sourceUrl"].toString();
    // Keep source attribution when a later local rescan sees the same file.
    auto existing = rows("SELECT metadata,source_url FROM tracks WHERE path=?", {path});
    QJsonObject metadata = existing.isEmpty() ? QJsonObject{} : existing[0].toObject()["metadata"].toObject();
    auto oldMetadata = metadata;
    for (auto it = m.begin(); it != m.end(); ++it) metadata[it.key()] = it.value();
    if (source.isEmpty() && !existing.isEmpty()) source = existing[0].toObject()["source_url"].toString();
    if (!source.isEmpty() && m["sourceUrl"].toString().isEmpty()) {
        for (auto key : {"title","artist","album","date","trackNumber"})
            if (oldMetadata.contains(key)) metadata[key] = oldMetadata[key];
    }
    auto overrides = oldMetadata["overrides"].toObject();
    for (auto it = overrides.begin(); it != overrides.end(); ++it) metadata[it.key()] = it.value();
    query("INSERT INTO tracks(path,title,artist,album,duration,metadata,size,modified,source_url) VALUES(?,?,?,?,?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET title=excluded.title,artist=excluded.artist,album=excluded.album,duration=excluded.duration,metadata=excluded.metadata,size=excluded.size,modified=excluded.modified,missing=0,source_url=excluded.source_url",
          {path, metadata["title"].toString(), metadata["artist"].toString(""), metadata["album"].toString(""), metadata["duration"].toDouble(), QString::fromUtf8(QJsonDocument(metadata).toJson(QJsonDocument::Compact)), f.size(), f.lastModified().toMSecsSinceEpoch(), source.isEmpty() ? QVariant() : QVariant(source)});
    auto q = query("SELECT id FROM tracks WHERE path=?", {path}); q.next(); return q.value(0).toLongLong();
}
QJsonObject Library::list(const QJsonObject &p) const {
    int limit = p["limit"].toInt(100), offset = p["offset"].toInt(0);
    require(limit > 0 && limit <= 500 && offset >= 0, "limit must be 1..500 and offset nonnegative");
    QString where = " WHERE 1=1"; QVariantList args;
    if (p["liked"].toBool()) where += " AND liked=1";
    if (!p["includeMissing"].toBool()) where += " AND missing=0";
    auto text = p["search"].toString().trimmed();
    if (!text.isEmpty()) {
        text.replace('\\', "\\\\").replace('%', "\\%").replace('_', "\\_");
        where += " AND (title LIKE ? ESCAPE '\\' OR artist LIKE ? ESCAPE '\\' OR album LIKE ? ESCAPE '\\')";
        for (int i = 0; i < 3; ++i) args << "%" + text + "%";
    }
    for (auto key : {"artist", "album"}) if (p.contains(key)) { where += " AND " + QString(key) + "=?"; args << p[key].toString(); }
    const QMap<QString, QString> sorts{{"title","title COLLATE NOCASE"},{"artist","artist COLLATE NOCASE,title COLLATE NOCASE"},{"album","album COLLATE NOCASE,title COLLATE NOCASE"},{"recent","added_at DESC,id DESC"},{"played","last_played DESC"}};
    auto sort = p["sort"].toString("title"); require(sorts.contains(sort), "Unknown sort");
    auto count = query("SELECT COUNT(*) FROM tracks" + where, args); count.next();
    auto pageArgs = args; pageArgs << limit << offset;
    return {{"total", count.value(0).toInt()}, {"items", rows("SELECT * FROM tracks" + where + " ORDER BY " + sorts[sort] + ",id LIMIT ? OFFSET ?", pageArgs)}};
}
QJsonObject Library::setting(const QString &key) const {
    auto q = query("SELECT value FROM settings WHERE key=?", {key});
    return q.next() ? QJsonDocument::fromJson(q.value(0).toByteArray()).object() : QJsonObject{};
}
void Library::setSetting(const QString &key, const QJsonObject &value) {
    query("INSERT INTO settings VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", {key, QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact))});
}
void Library::saveJob(const QJsonObject &job) {
    query("INSERT INTO jobs VALUES(?,?) ON CONFLICT(id) DO UPDATE SET value=excluded.value", {job["id"].toString(), QString::fromUtf8(QJsonDocument(job).toJson(QJsonDocument::Compact))});
}
QJsonObject Library::job(const QString &id) const {
    auto q = query("SELECT value FROM jobs WHERE id=?", {id});
    require(q.next(), "Job not found", "not_found"); return QJsonDocument::fromJson(q.value(0).toByteArray()).object();
}
QJsonValue Library::call(const QString &method, const QJsonObject &p) {
    if (method == "library.list") return list(p);
    if (method == "library.track") return track(requiredId(p));
    if (method == "library.update") {
        auto id = requiredId(p); auto row = track(id); auto metadata = row["metadata"].toObject();
        require(p["fields"].isObject(),"fields must be an object"); auto fields = p["fields"].toObject();
        auto overrides = metadata["overrides"].toObject();
        const QSet<QString> allowed{"title","artist","album","albumArtist","genre","date","trackNumber"};
        for (auto it = fields.begin(); it != fields.end(); ++it) {
            require(allowed.contains(it.key()) && it.value().isString() && it.value().toString().size() <= 1000,"Invalid metadata field: " + it.key());
            require(it.key() != "title" || !it.value().toString().trimmed().isEmpty(),"title cannot be empty");
            metadata[it.key()] = it.value().toString().trimmed(); overrides[it.key()] = metadata[it.key()];
        }
        metadata["overrides"] = overrides;
        query("UPDATE tracks SET title=?,artist=?,album=?,metadata=? WHERE id=?",{metadata["title"].toString(),metadata["artist"].toString(""),metadata["album"].toString(""),QString::fromUtf8(QJsonDocument(metadata).toJson(QJsonDocument::Compact)),id});
        return track(id);
    }
    if (method == "library.like") {
        auto id = requiredId(p); track(id); require(p["liked"].isBool(), "liked must be boolean");
        query("UPDATE tracks SET liked=? WHERE id=?", {p["liked"].toBool(), id}); return track(id);
    }
    if (method == "library.remove") {
        auto id = requiredId(p); track(id); query("DELETE FROM tracks WHERE id=?", {id}); return true;
    }
    if (method == "library.albums") return rows("SELECT album,artist,COUNT(*) AS tracks,SUM(duration) AS duration FROM tracks WHERE missing=0 GROUP BY album,artist ORDER BY album COLLATE NOCASE");
    if (method == "library.artists") return rows("SELECT artist,COUNT(*) AS tracks FROM tracks WHERE missing=0 GROUP BY artist ORDER BY artist COLLATE NOCASE");
    if (method == "playlists.list") return rows("SELECT p.*,COUNT(t.track_id) AS tracks FROM playlists p LEFT JOIN playlist_tracks t ON t.playlist_id=p.id GROUP BY p.id ORDER BY p.name COLLATE NOCASE");
    if (method == "playlists.create") {
        auto name = requiredString(p,"name"); require(name.size() <= 200, "Name too long");
        auto q = query("INSERT INTO playlists(name) VALUES(?)", {name}); return QJsonObject{{"id", q.lastInsertId().toLongLong()}, {"name", name}};
    }
    if (method.startsWith("playlists.")) {
        auto id = requiredId(p); auto found = rows("SELECT * FROM playlists WHERE id=?", {id});
        require(!found.isEmpty(), "Playlist not found", "not_found");
        if (method == "playlists.get") { auto result = found[0].toObject(); result["items"] = rows("SELECT t.*,p.position FROM playlist_tracks p JOIN tracks t ON t.id=p.track_id WHERE p.playlist_id=? ORDER BY p.position", {id}); return result; }
        if (method == "playlists.rename") { auto name = requiredString(p,"name"); require(name.size() <= 200,"Name too long"); query("UPDATE playlists SET name=? WHERE id=?", {name,id}); return true; }
        if (method == "playlists.delete") { query("DELETE FROM playlists WHERE id=?", {id}); return true; }
        if (method == "playlists.setTracks") {
            require(p["tracks"].isArray(), "tracks must be an array"); auto ids = p["tracks"].toArray(); require(ids.size() <= 10000,"Playlist too large");
            for (auto v : ids) track(requiredId({{"id",v}}));
            require(db_.transaction(), db_.lastError().text(), "storage_error");
            try {
                query("DELETE FROM playlist_tracks WHERE playlist_id=?", {id});
                int pos = 0; for (auto v : ids) query("INSERT INTO playlist_tracks VALUES(?,?,?)", {id,pos++,v.toInteger()});
                require(db_.commit(),db_.lastError().text(),"storage_error");
            } catch (...) { db_.rollback(); throw; }
            return true;
        }
    }
    if (method == "settings.get") return setting("preferences");
    if (method == "settings.set") { require(p["value"].isObject(), "value must be an object"); setSetting("preferences",p["value"].toObject()); return true; }
    throw Error("unknown_method", "Unknown method: " + method);
}
}
