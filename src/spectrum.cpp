#include "spectrum.h"
#include <array>
#include <complex>
#include <cmath>
#include <cstring>
#include <numbers>

namespace music {
namespace {
constexpr int samples = 1024, bands = 48, rate = 32000;
constexpr double secondsPerFrame = double(samples)/rate;
using Complex = std::complex<double>;
QByteArray transform(const QByteArray &pcm) {
    std::array<Complex,samples> data;
    for (int i = 0; i < samples; ++i) {
        quint32 bits = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(pcm.constData()+4*i));
        float sample; std::memcpy(&sample,&bits,sizeof(sample));
        if (!std::isfinite(sample)) sample = 0;
        data[i] = sample * (0.5-0.5*std::cos(2*std::numbers::pi*i/(samples-1)));
    }
    for (int i = 1, j = 0; i < samples; ++i) {
        int bit = samples >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i],data[j]);
    }
    for (int length = 2; length <= samples; length <<= 1) {
        auto step = std::polar(1.0,-2*std::numbers::pi/length);
        for (int start = 0; start < samples; start += length) {
            Complex w{1,0};
            for (int j = 0; j < length/2; ++j) {
                auto a = data[start+j], b = data[start+j+length/2]*w;
                data[start+j] = a+b; data[start+j+length/2] = a-b; w *= step;
            }
        }
    }
    QByteArray result(bands,0);
    for (int band = 0; band < bands; ++band) {
        double low = 30*std::pow(16000.0/30, double(band)/bands);
        double high = 30*std::pow(16000.0/30, double(band+1)/bands);
        int first = std::clamp(int(std::floor(low*samples/rate)),1,samples/2);
        int last = std::clamp(int(std::ceil(high*samples/rate)),first+1,samples/2+1);
        double peak = 0;
        for (int i = first; i < last; ++i) peak = std::max(peak,std::abs(data[i])*4/samples);
        // Quantize in dB to preserve quiet musical detail; frame() returns linear magnitude.
        double db = peak > 0 ? 20*std::log10(peak) : -80;
        result[band] = static_cast<char>(std::lround(std::clamp((db+80)/80,0.0,1.0)*255));
    }
    return result;
}
}
Spectrum::Spectrum(Library &library, Player &player, QObject *parent) : QObject(parent), library_(library), player_(player) {
    timer_.setInterval(33);
    connect(&timer_,&QTimer::timeout,this,[this] { sync(); emit changed(frame()); });
}
Spectrum::~Spectrum() {
    if (analysis_) analysis_->cancelled = true;
    future_.waitForFinished();
}
void Spectrum::decode(std::shared_ptr<Analysis> state, QString executable, QString path) {
    QProcess process;
    process.start(executable,{"-nostdin","-v","error","-protocol_whitelist","file,pipe","-i",path,"-vn","-ac","1","-ar",QString::number(rate),"-f","f32le","pipe:1"});
    if (!process.waitForStarted(5000)) { std::lock_guard lock(state->mutex); state->error = process.errorString(); state->complete = true; return; }
    QByteArray pending, errors;
    QElapsedTimer activity; activity.start();
    while (process.state() != QProcess::NotRunning || process.bytesAvailable() > 0) {
        if (state->cancelled) { process.kill(); process.waitForFinished(3000); return; }
        process.waitForReadyRead(100);
        auto bytes = process.readAllStandardOutput();
        if (!bytes.isEmpty()) activity.restart();
        pending += bytes; errors += process.readAllStandardError(); errors = errors.right(4000);
        QByteArray batch;
        int offset = 0;
        while (pending.size()-offset >= samples*4 && !state->cancelled) {
            batch += transform(pending.mid(offset,samples*4)); offset += samples*4;
        }
        pending.remove(0,offset);
        if (!batch.isEmpty()) {
            std::lock_guard lock(state->mutex);
            if (state->frames.size()+batch.size() > 64*1024*1024) { state->error = "Spectrum cache exceeded 64 MiB"; state->cancelled = true; }
            else state->frames += batch;
        }
        if (activity.elapsed() > 30000) { process.kill(); process.waitForFinished(3000); errors = "Spectrum decoder timed out"; break; }
    }
    // Pad the final fraction of a frame, so the end of the track can still be analyzed.
    if (!pending.isEmpty() && !state->cancelled) {
        pending.resize(samples*4,0);
        std::lock_guard lock(state->mutex); state->frames += transform(pending);
    }
    std::lock_guard lock(state->mutex);
    if (process.exitCode() != 0 || process.exitStatus() != QProcess::NormalExit) state->error = errors.isEmpty() ? "Spectrum decoder failed" : QString::fromUtf8(errors);
    state->complete = true;
}
void Spectrum::sync() {
    if (!enabled_) return;
    auto playback = player_.state(); auto id = playback["trackId"].toInteger();
    if (id == trackId_) return;
    if (analysis_) analysis_->cancelled = true;
    trackId_ = id; analysis_.reset();
    if (id <= 0) return;
    analysis_ = std::make_shared<Analysis>();
    try {
        auto path = canonicalFile(library_.track(id)["path"].toString());
        auto executable = toolPath("ffmpeg");
        future_ = QtConcurrent::run(&Spectrum::decode,analysis_,executable,path);
    } catch (const Error &e) { analysis_->error = QString::fromUtf8(e.what()); analysis_->complete = true; }
}
QJsonObject Spectrum::frame() {
    auto playback = player_.state(); QJsonArray levels;
    bool playing = enabled_ && playback["status"] == "playing" && !playback["paused"].toBool();
    double position = playback["position"].toDouble(), volume = playback["volume"].toDouble()/100;
    QByteArray values; QString error; bool ready = false, complete = false;
    if (analysis_) {
        std::lock_guard lock(analysis_->mutex);
        qint64 offset = qint64(std::floor(position/secondsPerFrame))*bands;
        if (offset >= 0 && offset+bands <= analysis_->frames.size()) { values = analysis_->frames.mid(offset,bands); ready = true; }
        error = analysis_->error; complete = analysis_->complete;
    }
    double bass = 0, energy = 0;
    for (int i = 0; i < bands; ++i) {
        double level = 0;
        if (playing && ready && static_cast<unsigned char>(values[i]) != 0)
            level = std::pow(10.0,((static_cast<unsigned char>(values[i])/255.0)*80-80)/20)*volume;
        levels.append(level); energy += level;
        if (i < 6) bass += level;
    }
    return {{"enabled",enabled_},{"trackId",playback["trackId"]},{"position",position},{"ready",ready},{"complete",complete},
            {"bands",levels},{"bass",bass/6},{"energy",energy/bands},{"minHz",30},{"maxHz",16000},{"frameSeconds",secondsPerFrame},{"error",error}};
}
QJsonValue Spectrum::call(const QString &method, const QJsonObject &params) {
    if (method == "analysis.enable") {
        require(params["enabled"].isBool(),"enabled must be boolean"); enabled_ = params["enabled"].toBool();
        if (enabled_) { timer_.start(); sync(); }
        else { timer_.stop(); if (analysis_) analysis_->cancelled = true; analysis_.reset(); trackId_ = 0; emit changed(frame()); }
    } else require(method == "analysis.state","Unknown analysis method","unknown_method");
    sync(); return frame();
}
}
