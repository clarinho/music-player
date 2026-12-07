#pragma once
#include "common.h"
#include <QtSql>

namespace music {
class Library {
public:
    explicit Library(const QString &directory);
    ~Library();
    QSqlQuery query(const QString &sql, const QVariantList &args = {}) const;
    QJsonArray rows(const QString &sql, const QVariantList &args = {}) const;
    QJsonObject track(qint64 id) const;
    qint64 upsert(const QJsonObject &metadata);
    QJsonObject list(const QJsonObject &params) const;
    QJsonValue call(const QString &method, const QJsonObject &params);
    QJsonObject setting(const QString &key) const;
    void setSetting(const QString &key, const QJsonObject &value);
    void saveJob(const QJsonObject &job);
    QJsonObject job(const QString &id) const;
    QString directory() const { return directory_; }
private:
    QSqlDatabase db_;
    QString connection_, directory_;
};
}
