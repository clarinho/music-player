#include "service.h"
#include <iostream>

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv); app.setApplicationName("LocalMusic"); app.setOrganizationName("LocalMusic"); app.setApplicationVersion("0.1.0");
    QCommandLineParser parser; parser.setApplicationDescription("Headless local music backend; no UI"); parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"data-dir","Database and managed download directory","path",QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)});
    parser.addOption({"port","Loopback port (0 selects an available port)","port","0"});
    parser.addOption({"silent-output","Use a null audio device for automated tests"}); parser.process(app);
    try {
        music::initializeRuntime();
        bool ok = false; auto port = parser.value("port").toUInt(&ok); music::require(ok && port <= 65535,"Invalid port");
        auto directory = QDir(parser.value("data-dir")).absolutePath();
        music::require(QDir().mkpath(directory),"Cannot create data directory","storage_error");
        QLockFile lock(QDir(directory).filePath("backend.lock")); lock.setStaleLockTime(0);
        music::require(lock.tryLock(),"Another backend is using this data directory","already_running");
        music::Service service(directory,parser.isSet("silent-output"));
        QJsonObject ready{{"event","ready"},{"host","127.0.0.1"},{"port",service.listen(static_cast<quint16>(port))},{"token",service.token()},{"protocolVersion",1}};
        std::cout << QJsonDocument(ready).toJson(QJsonDocument::Compact).constData() << std::endl;
        return app.exec();
    } catch (const std::exception &e) { std::cerr << e.what() << std::endl; return 1; }
}
