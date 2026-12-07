#pragma once
#include "library.h"
#include <QtNetwork>
#include <QtConcurrent>
#include <functional>

namespace music {
class Jobs : public QObject {
    Q_OBJECT
public:
    explicit Jobs(Library &library, QObject *parent = nullptr);
    ~Jobs() override;
    QJsonValue call(const QString &method, const QJsonObject &params);
signals:
    void changed(const QJsonObject &job);
    void libraryChanged();
private:
    struct Active {
        QJsonObject data;
        QPointer<QProcess> process;
        QPointer<QNetworkReply> reply;
        std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
        QStringList files;
        int cursor = 0;
        QByteArray output, error;
        QElapsedTimer emitted;   // throttles ephemeral progress events
    };
    using Job = std::shared_ptr<Active>;
    Job create(const QString &type, const QJsonObject &fields);
    Job find(const QString &id);
    void update(Job job, const QString &state = {});
    void fail(Job job, const QString &code, const QString &message);
    using OnError = std::function<void(const Error &)>;
    // onError, when given, receives failures instead of failing the whole job (collection items).
    void run(Job job, const QString &tool, const QStringList &args, int timeoutMs, std::function<void(QByteArray)> done, OnError onError = {});
    void probe(Job job, const QString &path, std::function<void(QJsonObject)> done, OnError onError = {});
    void get(Job job, const QUrl &url, std::function<void(QByteArray)> done, OnError onError = {});
    void runSearch(Job job, const QJsonObject &item, std::function<void(QJsonArray)> done, OnError onError = {});
    void fetchAudio(Job job, const QString &url, const QString &stage, std::function<void(QString)> done, OnError onError = {});
    void storeAudio(Job job, const QString &path, const QString &sourceUrl, const QString &downloadUrl, const QJsonObject &sourceMetadata,
                    std::function<void(qint64)> done, OnError onError = {});
    void scan(Job job);
    void scanNext(Job job);
    void resolve(Job job);
    void search(Job job);
    void download(Job job);
    void resolveCollection(Job job, const Source &source);
    void listed(Job job, QJsonObject collection);
    void matchNext(Job job);
    void downloadNext(Job job);
    void setItem(Job job, int index, const QJsonObject &fields, bool save = true);
    int running() const;
    void checkTools(Job job, const QString &repository);
    void updateYtDlp(Job job);
    void saveTo(Job job, const QUrl &url, const QString &path, std::function<void()> done);
    Library &library_;
    QNetworkAccessManager network_;
    QMap<QString, Job> active_;
};
}
