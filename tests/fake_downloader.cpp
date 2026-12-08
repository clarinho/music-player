// Deterministic subprocess fixture: exercises the real QProcess/ffprobe/import
// boundary without depending on public services or downloading third-party music.
#include <QtCore>
#include <iostream>

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv); auto args = app.arguments();
    if (args.last().contains("failfailfai")) { std::cerr << "fixture provider unavailable"; return 2; }
    // An "old yt-dlp" in the desktop tests: fails one video the way YouTube breaks old versions.
    if (qEnvironmentVariableIsSet("LOCALMUSIC_FAKE_OUTDATED") && args.last().contains("zyxwvutsrqp")) { std::cerr << "ERROR: [youtube] zyxwvutsrqp: Requested format is not available"; return 1; }
    if (args.last().contains("outdatedxxx")) { std::cerr << "ERROR: [youtube] outdatedxxx: Requested format is not available. Use --list-formats for a list of available formats"; return 1; }
    if (args.last().contains("slowslowslo")) QThread::sleep(10);
    if (args.contains("--yes-playlist")) {   // playlist listing
        std::cout << R"({"title":"Fixture Mix","channel":"Fixture Channel","entries":[)"
                  << R"({"id":"aaaaaaaaaaa","title":"Low Tide","channel":"Polar","duration":1},)"
                  << R"({"id":"bbbbbbbbbbb","title":"[Private video]"},)"
                  << R"({"id":"failfailfai","title":"Broken upload","channel":"Polar","duration":1}]})" << std::endl;
        return 0;
    }
    if (args.contains("--dump-single-json")) {
        // Optional canned results ({"query words": [entries]}), used for the README screenshots.
        QFile canned(qEnvironmentVariable("LOCALMUSIC_FAKE_SEARCH"));
        if (!canned.fileName().isEmpty() && canned.open(QIODevice::ReadOnly)) {
            auto results = QJsonDocument::fromJson(canned.readAll()).object();
            for (auto it = results.begin(); it != results.end(); ++it)
                if (args.last().contains(it.key(), Qt::CaseInsensitive)) {
                    std::cout << QJsonDocument(QJsonObject{{"entries",it.value()}}).toJson(QJsonDocument::Compact).constData() << std::endl;
                    return 0;
                }
        }
        std::cout << R"({"entries":[{"id":"abcdefghijk","title":"Candidate","uploader":"Fixture artist","duration":1}]})" << std::endl;
        return 0;
    }
    int index = args.indexOf("--output"); if (index < 0 || index+1 >= args.size()) return 3;
    auto path = args[index+1]; path.replace("%(ext)s","wav");
    QFile file(path); if (!file.open(QIODevice::WriteOnly)) return 4;
    QDataStream out(&file); out.setByteOrder(QDataStream::LittleEndian);
    const quint32 length = 44100*2;
    out.writeRawData("RIFF",4); out << quint32(length+36); out.writeRawData("WAVEfmt ",8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(44100) << quint32(88200) << quint16(2) << quint16(16);
    out.writeRawData("data",4); out << length;
    for (quint32 i = 0; i < length/2; ++i) out << qint16(i % 200);
    file.close();
    QFile info(QDir(QFileInfo(path).absolutePath()).filePath("audio.info.json")); if (!info.open(QIODevice::WriteOnly)) return 5;
    info.write(R"({"title":"Downloaded song","artist":"Fixture artist","album":"Fixture album"})"); info.close();
    std::cout << "{\"downloaded\":88244,\"total\":88244}" << std::endl;
    std::cout << QJsonDocument(QJsonObject{{"file",path}}).toJson(QJsonDocument::Compact).constData() << std::endl;
    return 0;
}
