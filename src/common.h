#pragma once
#include <QtCore>
#include <stdexcept>

namespace music {
// Call after constructing QCoreApplication and before creating services/threads.
void initializeRuntime();
struct Error : std::runtime_error {
    QString code;
    Error(QString code, QString message) : std::runtime_error(message.toStdString()), code(std::move(code)) {}
};
void require(bool condition, const QString &message, const QString &code = "invalid_argument");
QString requiredString(const QJsonObject &obj, const QString &key);
qint64 requiredId(const QJsonObject &obj, const QString &key = "id");
QString canonicalFile(const QString &path);
// kind: "track" for a single song, or "playlist"/"album" for a collection link.
// country: storefront for Apple Music links (lowercase ISO code), empty otherwise.
struct Source { QString provider; QString url; QString id; QString kind = "track"; QString country = {}; };
Source parseSource(const QString &input);
QJsonObject probeMetadata(const QJsonObject &probe, const QString &path);
QString toolPath(const QString &name);   // throws missing_dependency
// source: "override" (LOCALMUSIC_<NAME>), "managed" (kept updated by this app), "system" (PATH) or "missing".
struct ToolLocation { QString path; QString source; };
ToolLocation locateTool(const QString &name);
void setManagedToolDirectory(const QString &directory);
QString managedToolPath(const QString &name);
}
