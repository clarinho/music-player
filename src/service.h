#pragma once
#include "player.h"
#include "jobs.h"
#include "spectrum.h"

namespace music {
class Service : public QObject {
    Q_OBJECT
public:
    Service(const QString &directory, bool silentOutput, QObject *parent = nullptr);
    QJsonValue call(const QString &method, const QJsonObject &params);
    quint16 listen(quint16 port = 0);
    QString token() const { return token_; }
signals:
    void event(const QString &name, const QJsonObject &data);
private:
    void accept();
    void broadcast(const QString &name, const QJsonObject &data);
    Library library_;
    Player player_;
    Jobs jobs_;
    Spectrum spectrum_;
    QTcpServer server_;
    QString token_;
};
}
