#pragma once
#include "library.h"
#include <mpv/client.h>
#include <random>

namespace music {
class Player : public QObject {
    Q_OBJECT
public:
    Player(Library &library, bool silentOutput, QObject *parent = nullptr);
    ~Player() override;
    QJsonObject state() const;
    QJsonValue call(const QString &method, const QJsonObject &params);
    void save();
    void removeTrack(qint64 id);
signals:
    void changed(const QJsonObject &state);
    void failed(const QString &message);
private:
    void drain();
    void command(const QStringList &args);
    void load(int orderIndex, double position = 0, bool paused = false);
    void advance(bool automatic);
    void reorder();
    void removeIndex(int index);
    void publish();
    Library &library_;
    mpv_handle *mpv_ = nullptr;
    QVector<qint64> queue_;
    QVector<int> order_;
    int cursor_ = -1;
    bool shuffle_ = false, paused_ = true, loaded_ = false;
    QString repeat_ = "off", status_ = "stopped";
    double position_ = 0, duration_ = 0, volume_ = 80, pendingSeek_ = 0;
    QTimer publishTimer_, saveTimer_;
    QByteArray savedState_;
    std::mt19937 random_{std::random_device{}()};
};
}
