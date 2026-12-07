#include "player.h"
#include <numeric>
#include <cmath>

namespace music {
Player::Player(Library &library, bool silentOutput, QObject *parent) : QObject(parent), library_(library) {
    mpv_ = mpv_create(); require(mpv_, "Cannot allocate audio player", "playback_error");
    for (auto option : {std::pair{"vid","no"}, {"audio-display","no"}, {"terminal","no"}, {"input-default-bindings","no"}, {"config","no"}, {"idle","yes"}})
        mpv_set_option_string(mpv_, option.first, option.second);
    if (silentOutput) mpv_set_option_string(mpv_, "ao", "null");
    auto error = mpv_initialize(mpv_);
    if (error < 0) { mpv_terminate_destroy(mpv_); mpv_ = nullptr; throw Error("playback_error", mpv_error_string(error)); }
    mpv_observe_property(mpv_, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, 0, "pause", MPV_FORMAT_FLAG);
    mpv_set_wakeup_callback(mpv_, [](void *ctx) {
        auto self = static_cast<Player *>(ctx);
        QMetaObject::invokeMethod(self, [self] { self->drain(); }, Qt::QueuedConnection);
    }, this);
    publishTimer_.setSingleShot(true); publishTimer_.setInterval(100);
    connect(&publishTimer_, &QTimer::timeout, this, [this] { emit changed(state()); });
    saveTimer_.setInterval(5000);
    connect(&saveTimer_, &QTimer::timeout, this, [this] { try { save(); } catch (const Error &e) { emit failed(e.what()); } });
    saveTimer_.start();
    auto saved = library_.setting("session");
    for (const auto &v : saved["queue"].toArray()) {
        try { auto id = requiredId({{"id",v}}); library_.track(id); queue_.append(id); } catch (const Error &) {}
    }
    volume_ = std::clamp(saved["volume"].toDouble(80), 0.0, 100.0);
    mpv_set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &volume_);
    repeat_ = saved["repeat"].toString("off");
    if (repeat_ != "off" && repeat_ != "one" && repeat_ != "all") repeat_ = "off";
    reorder();
    shuffle_ = saved["shuffle"].toBool();
    int index = saved["queueIndex"].toInt(-1);
    if (index >= 0 && index < queue_.size()) {
        try { load(index, saved["position"].toDouble(), true); } catch (const Error &) { cursor_ = -1; }
    }
    reorder();
}
Player::~Player() {
    try { save(); } catch (...) {}
    if (mpv_) { mpv_set_wakeup_callback(mpv_, nullptr, nullptr); mpv_terminate_destroy(mpv_); }
}
void Player::command(const QStringList &args) {
    QList<QByteArray> bytes; for (const auto &a : args) bytes << a.toUtf8();
    QVector<const char *> ptrs; for (const auto &b : bytes) ptrs << b.constData(); ptrs << nullptr;
    int result = mpv_command_async(mpv_, 0, ptrs.data());
    require(result >= 0, mpv_error_string(result), "playback_error");
}
QJsonObject Player::state() const {
    QJsonArray tracks, order; for (auto id : queue_) tracks.append(id); for (auto i : order_) order.append(i);
    int index = cursor_ >= 0 && cursor_ < order_.size() ? order_[cursor_] : -1;
    return {{"status", status_}, {"paused", paused_}, {"position", position_}, {"duration", duration_},
            {"volume", volume_}, {"shuffle", shuffle_}, {"repeat", repeat_}, {"queue", tracks},
            {"playOrder", order}, {"queueIndex", index}, {"trackId", index >= 0 ? QJsonValue(queue_[index]) : QJsonValue()}};
}
void Player::publish() { if (!publishTimer_.isActive()) publishTimer_.start(); }
void Player::save() {
    auto value = state(); auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
    if (bytes != savedState_) { library_.setSetting("session", value); savedState_ = bytes; }
}
void Player::reorder() {
    int current = cursor_ >= 0 && cursor_ < order_.size() ? order_[cursor_] : -1;
    order_.resize(queue_.size()); std::iota(order_.begin(),order_.end(),0);
    if (shuffle_) {
        if (current >= 0 && current < order_.size()) { order_.removeOne(current); order_.prepend(current); }
        std::shuffle(order_.begin() + (current >= 0 ? 1 : 0), order_.end(), random_);
    }
    cursor_ = current >= 0 ? static_cast<int>(order_.indexOf(current)) : -1;
}
void Player::removeIndex(int index) {
    require(index >= 0 && index < queue_.size(),"Queue index out of bounds");
    int removedOrder = static_cast<int>(order_.indexOf(index));
    bool current = cursor_ == removedOrder;
    bool resume = !paused_;
    queue_.removeAt(index); order_.removeAt(removedOrder);
    for (auto &entry : order_) if (entry > index) --entry;
    if (removedOrder < cursor_) --cursor_;
    if (current) {
        command({"stop"}); loaded_ = false; paused_ = true; position_ = duration_ = 0; status_ = "stopped";
        cursor_ = -1;
        if (!order_.isEmpty()) {
            try { load(std::min(removedOrder,static_cast<int>(order_.size())-1),0,!resume); }
            catch (const Error &e) { emit failed(e.what()); }
        }
    }
}
void Player::removeTrack(qint64 id) {
    for (int i = static_cast<int>(queue_.size())-1; i >= 0; --i) if (queue_[i] == id) removeIndex(i);
    publish(); save();
}
void Player::load(int orderIndex, double position, bool paused) {
    require(orderIndex >= 0 && orderIndex < order_.size(), "Queue index out of bounds");
    auto track = library_.track(queue_[order_[orderIndex]]);
    auto path = canonicalFile(track["path"].toString());
    int flag = paused ? 1 : 0;
    int result = mpv_set_property(mpv_, "pause", MPV_FORMAT_FLAG, &flag);
    require(result >= 0, mpv_error_string(result), "playback_error");
    command({"loadfile", path, "replace"});
    cursor_ = orderIndex; position_ = 0; duration_ = track["duration"].toDouble();
    pendingSeek_ = std::clamp(position,0.0,duration_); paused_ = paused; loaded_ = false; status_ = "loading";
    publish(); save();
}
void Player::advance(bool automatic) {
    if (order_.isEmpty()) return;
    if (automatic && repeat_ == "one" && cursor_ >= 0) { load(cursor_); return; }
    int next = cursor_ + 1;
    if (next >= order_.size() && repeat_ == "all") next = 0;
    // Missing files do not trap the player in a failing repeat loop.
    for (int attempts = 0; attempts < order_.size() && next < order_.size(); ++attempts, ++next) {
        try { load(next); return; } catch (const Error &e) { emit failed(e.what()); }
    }
    command({"stop"}); status_ = "stopped"; paused_ = true; loaded_ = false; position_ = 0; publish(); save();
}
void Player::drain() {
    for (;;) {
        auto event = mpv_wait_event(mpv_, 0);
        if (event->event_id == MPV_EVENT_NONE) break;
        try {
            if (event->event_id == MPV_EVENT_PROPERTY_CHANGE) {
                auto p = static_cast<mpv_event_property *>(event->data);
                if (!p->data) continue;
                if (qstrcmp(p->name,"time-pos") == 0) position_ = *static_cast<double *>(p->data);
                if (qstrcmp(p->name,"duration") == 0) duration_ = *static_cast<double *>(p->data);
                if (qstrcmp(p->name,"pause") == 0) {
                    paused_ = *static_cast<int *>(p->data);
                    if (loaded_) status_ = paused_ ? "paused" : "playing";
                }
                publish();
            } else if (event->event_id == MPV_EVENT_FILE_LOADED) {
                loaded_ = true; status_ = paused_ ? "paused" : "playing";
                if (pendingSeek_ > 0) command({"seek",QString::number(pendingSeek_,'f',3),"absolute+exact"});
                pendingSeek_ = 0;
                if (!paused_ && cursor_ >= 0) library_.query("UPDATE tracks SET play_count=play_count+1,last_played=CURRENT_TIMESTAMP WHERE id=?",{queue_[order_[cursor_]]});
                publish();
            } else if (event->event_id == MPV_EVENT_END_FILE) {
                auto end = static_cast<mpv_event_end_file *>(event->data);
                if (end->reason == MPV_END_FILE_REASON_EOF && loaded_) { loaded_ = false; advance(true); }
                else if (end->reason == MPV_END_FILE_REASON_ERROR) {
                    status_ = "error"; loaded_ = false; paused_ = true; emit failed(mpv_error_string(end->error)); publish();
                }
            } else if (event->event_id == MPV_EVENT_COMMAND_REPLY && event->error < 0) {
                emit failed(mpv_error_string(event->error));
            }
        } catch (const Error &e) { status_ = "error"; paused_ = true; emit failed(e.what()); publish(); }
    }
}
QJsonValue Player::call(const QString &method, const QJsonObject &p) {
    if (method == "player.state") return state();
    if (method == "queue.set") {
        require(p["tracks"].isArray(), "tracks must be an array"); auto ids = p["tracks"].toArray();
        require(ids.size() <= 10000,"Queue too large");
        QVector<qint64> newQueue;
        for (auto v : ids) { auto id = requiredId({{"id",v}}); library_.track(id); newQueue.append(id); }
        int index = p["index"].toInt(0);
        require(newQueue.isEmpty() || (index >= 0 && index < newQueue.size()),"Queue index out of bounds");
        command({"stop"}); queue_ = newQueue; order_.clear(); cursor_ = -1; reorder();
        loaded_ = false; paused_ = true; position_ = duration_ = 0; status_ = "stopped";
        if (!queue_.isEmpty()) load(static_cast<int>(order_.indexOf(index)),0,!p["play"].toBool());
    } else if (method == "queue.remove") {
        removeIndex(p["index"].toInt(-1));
    } else if (method == "queue.move") {
        int from = p["from"].toInt(-1), to = p["to"].toInt(-1);
        require(from >= 0 && from < queue_.size() && to >= 0 && to < queue_.size(),"Queue index out of bounds");
        queue_.move(from,to);
        for (auto &index : order_) {
            if (index == from) index = to;
            else if (from < to && index > from && index <= to) --index;
            else if (from > to && index >= to && index < from) ++index;
        }
        if (!shuffle_) reorder();
    } else if (method == "queue.append") {
        auto id = requiredId(p,"trackId"); library_.track(id); require(queue_.size() < 10000,"Queue too large");
        order_.append(static_cast<int>(queue_.size())); queue_.append(id);
    } else if (method == "player.play") {
        if (p.contains("index")) { int index = p["index"].toInt(-1); require(index >= 0 && index < queue_.size(),"Queue index out of bounds"); load(static_cast<int>(order_.indexOf(index))); }
        else if (!loaded_) { require(!queue_.isEmpty(),"Queue is empty"); load(cursor_ >= 0 ? cursor_ : 0); }
        else { int flag = 0; mpv_set_property(mpv_,"pause",MPV_FORMAT_FLAG,&flag); paused_ = false; status_ = "playing"; }
    } else if (method == "player.pause") { int flag = 1; mpv_set_property(mpv_,"pause",MPV_FORMAT_FLAG,&flag); paused_ = true; if (loaded_) status_ = "paused"; }
    else if (method == "player.stop") { command({"stop"}); loaded_ = false; paused_ = true; status_ = "stopped"; position_ = 0; }
    else if (method == "player.next") advance(false);
    else if (method == "player.previous") {
        require(!queue_.isEmpty(),"Queue is empty");
        if (position_ > 3 && loaded_) command({"seek","0","absolute+exact"});
        else load(std::max(0,cursor_-1));
    } else if (method == "player.seek") {
        double position = p["position"].toDouble(-1); require(loaded_ && std::isfinite(position) && position >= 0 && position <= duration_,"Seek requires loaded audio and a position within its duration");
        command({"seek",QString::number(position,'f',3),"absolute+exact"});
    } else if (method == "player.volume") {
        double volume = p["volume"].toDouble(-1); require(std::isfinite(volume) && volume >= 0 && volume <= 100,"volume must be 0..100");
        auto result = mpv_set_property(mpv_,"volume",MPV_FORMAT_DOUBLE,&volume); require(result >= 0,mpv_error_string(result),"playback_error"); volume_ = volume;
    } else if (method == "player.shuffle") { require(p["enabled"].isBool(),"enabled must be boolean"); shuffle_ = p["enabled"].toBool(); reorder(); }
    else if (method == "player.repeat") { auto mode = requiredString(p,"mode"); require(mode == "off" || mode == "one" || mode == "all","repeat must be off, one, or all"); repeat_ = mode; }
    else throw Error("unknown_method","Unknown method: " + method);
    publish(); save(); return state();
}
}
