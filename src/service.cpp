#include "service.h"

namespace music {
Service::Service(const QString &directory, bool silentOutput, QObject *parent)
    : QObject(parent), library_(directory), player_(library_,silentOutput), jobs_(library_), spectrum_(library_,player_) {
    QByteArray bytes(32,Qt::Uninitialized);
    for (auto &b : bytes) b = static_cast<char>(QRandomGenerator::system()->generate() & 255);
    token_ = QString::fromLatin1(bytes.toHex());
    connect(&server_,&QTcpServer::newConnection,this,&Service::accept);
    connect(this,&Service::event,this,&Service::broadcast);
    connect(&player_,&Player::changed,this,[this](const QJsonObject &data) { emit event("player.changed",data); });
    connect(&player_,&Player::failed,this,[this](const QString &message) { emit event("player.error",{{"message",message}}); });
    connect(&jobs_,&Jobs::changed,this,[this](const QJsonObject &data) { emit event("job.changed",data); });
    connect(&jobs_,&Jobs::libraryChanged,this,[this] { emit event("library.changed",{}); });
    connect(&spectrum_,&Spectrum::changed,this,[this](const QJsonObject &data) { emit event("analysis.frame",data); });
}
QJsonValue Service::call(const QString &method, const QJsonObject &p) {
    if (method == "system.info") {
        QJsonObject tools;
        for (const auto &name : {"ffprobe","ffmpeg","yt-dlp"}) { try { tools[name] = toolPath(name); } catch (const Error &) { tools[name] = QJsonValue(); } }
        return QJsonObject{{"version","0.1.0"},{"protocolVersion",1},{"dataDirectory",library_.directory()},
                           {"tools",tools},{"audioEngine","libmpv"},{"platform",QSysInfo::productType()}};
    }
    if (method == "system.shutdown") { player_.save(); QTimer::singleShot(25,qApp,&QCoreApplication::quit); return true; }
    if (method.startsWith("player.") || method.startsWith("queue.")) return player_.call(method,p);
    if (method.startsWith("analysis.")) return spectrum_.call(method,p);
    if (method.startsWith("jobs.") || method.startsWith("imports.") || method.startsWith("tools.") || method == "library.scan" || method == "library.artwork") return jobs_.call(method,p);
    if (method == "library.remove") { auto id = requiredId(p); library_.track(id); player_.removeTrack(id); }
    auto result = library_.call(method,p);
    if (method == "library.like" || method == "library.remove" || method == "library.update" || (method.startsWith("playlists.") && method != "playlists.list" && method != "playlists.get")) emit event("library.changed",{});
    return result;
}
quint16 Service::listen(quint16 port) {
    require(server_.listen(QHostAddress::LocalHost,port),server_.errorString(),"network_error"); return server_.serverPort();
}
void Service::broadcast(const QString &name, const QJsonObject &data) {
    QByteArray line = QJsonDocument(QJsonObject{{"event",name},{"data",data}}).toJson(QJsonDocument::Compact) + '\n';
    for (auto socket : server_.findChildren<QTcpSocket *>()) {
        if (!socket->property("authenticated").toBool() || !socket->property("subscribed").toBool()) continue;
        if (socket->bytesToWrite() > 1024*1024) socket->abort(); else socket->write(line);
    }
}
void Service::accept() {
    while (server_.hasPendingConnections()) {
        auto socket = server_.nextPendingConnection(); socket->setReadBufferSize(1024*1024+1);
        if (server_.findChildren<QTcpSocket *>().size() > 16) { socket->abort(); socket->deleteLater(); continue; }
        connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
        auto authTimer = new QTimer(socket); authTimer->setSingleShot(true); authTimer->start(10000);
        connect(authTimer,&QTimer::timeout,socket,[socket] { if (!socket->property("authenticated").toBool()) socket->abort(); });
        connect(socket,&QTcpSocket::readyRead,this,[this,socket,authTimer] {
            if (socket->bytesAvailable() > 1024*1024) { socket->abort(); return; }
            while (socket->canReadLine()) {
                auto line = socket->readLine(); QJsonValue id; QJsonObject response;
                try {
                    QJsonParseError error; auto doc = QJsonDocument::fromJson(line,&error);
                    require(error.error == QJsonParseError::NoError && doc.isObject(),"Expected a JSON object","parse_error");
                    auto request = doc.object(); id = request["id"];
                    require(id.isDouble() || id.isString(),"Request id must be a number or string");
                    if (!socket->property("authenticated").toBool()) {
                        require(request["token"].toString() == token_,"Invalid session token","unauthorized");
                        socket->setProperty("authenticated",true); authTimer->stop();
                    }
                    auto method = requiredString(request,"method");
                    require(!request.contains("params") || request["params"].isObject(),"params must be an object");
                    auto params = request["params"].toObject(); QJsonValue result;
                    if (method == "events.subscribe") { socket->setProperty("subscribed",true); result = true; }
                    else if (method == "events.unsubscribe") { socket->setProperty("subscribed",false); result = true; }
                    else result = call(method,params);
                    response = {{"id",id},{"result",result}};
                } catch (const Error &e) { response = {{"id",id},{"error",QJsonObject{{"code",e.code},{"message",QString::fromUtf8(e.what())}}}}; }
                catch (const std::exception &e) { response = {{"id",id},{"error",QJsonObject{{"code","internal_error"},{"message",QString::fromUtf8(e.what())}}}}; }
                if (socket->bytesToWrite() > 1024*1024) { socket->abort(); return; }
                socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact)+'\n');
                if (!socket->property("authenticated").toBool()) { socket->disconnectFromHost(); return; }
            }
        });
    }
}
}
