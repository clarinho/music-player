#pragma once
#include "player.h"
#include <QtConcurrent>
#include <atomic>
#include <mutex>

namespace music {
// Optional file analysis, synchronized to the native player's clock. It does not
// play audio or open an output device. All FFT/decoding work stays off the host loop.
class Spectrum : public QObject {
    Q_OBJECT
public:
    Spectrum(Library &library, Player &player, QObject *parent = nullptr);
    ~Spectrum() override;
    QJsonValue call(const QString &method, const QJsonObject &params);
signals:
    void changed(const QJsonObject &frame);
private:
    struct Analysis {
        std::atomic_bool cancelled{false};
        std::mutex mutex;
        QByteArray frames; // 48 quantized linear-magnitude values per 1024 samples.
        QString error;
        bool complete = false;
    };
    void sync();
    QJsonObject frame();
    static void decode(std::shared_ptr<Analysis> state, QString executable, QString path);
    Library &library_;
    Player &player_;
    QTimer timer_;
    bool enabled_ = false;
    qint64 trackId_ = 0;
    std::shared_ptr<Analysis> analysis_;
    QFuture<void> future_;
};
}
