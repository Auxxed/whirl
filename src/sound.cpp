#include "sound.h"

#include <QStandardPaths>
#include <cmath>

namespace {

constexpr int rate = 48000;

// Adds a tone that starts at once and dies away.
void ring(QList<float> *out, double at, double frequency, double decay, double volume) {
    const qsizetype start = qsizetype(at * rate), length = qsizetype(decay * 6 * rate);
    if (out->size() < start + length)
        out->resize(start + length);
    for (qsizetype i = 0; i < length; ++i) {
        const double t = double(i) / rate;
        // Two milliseconds of fade-in keep the start from clicking.
        const double rise = std::min(1.0, t / .002);
        (*out)[start + i] += float(volume * rise * std::exp(-t / decay) * std::sin(2 * M_PI * frequency * t));
    }
}

} // namespace

Sound::Sound(QObject *parent, const QString &player)
    : QObject(parent), m_player(QStandardPaths::findExecutable(player)) {}

Sound::~Sound() {
    stop();
}

QList<double> Sound::tickTimes(double from, double to, int duration) {
    QList<double> times;
    // A card passes the pointer halfway between two whole positions. OutQuart
    // is 1 - (1 - t)^4, so its inverse says when.
    for (double edge = std::ceil(from - .5) + .5; edge < to; ++edge)
        if (edge > from)
            times << duration * (1 - std::pow(1 - (edge - from) / (to - from), .25));
    return times;
}

void Sound::spin(double from, double to, int duration, int delay) {
    QList<float> samples;
    double last = -1000;
    for (const double time : tickTimes(from, to, duration)) {
        // At full speed cards pass faster than an ear can count.
        if (time - last < 28)
            continue;
        last = time;
        const double slowing = time / duration;
        ring(&samples, (delay + time) / 1000, 1500 - 500 * slowing, .006 + .010 * slowing, .16 + .12 * slowing);
    }
    play(samples);
}

void Sound::land() {
    QList<float> samples;
    const double notes[] = {523.25, 659.25, 783.99, 1046.5};
    for (int i = 0; i < 4; ++i) {
        ring(&samples, i * .07, notes[i], .28, .14);
        ring(&samples, i * .07, notes[i] * 2, .12, .05);
    }
    play(samples);
}

void Sound::toss() {
    QList<float> samples(rate / 3);
    double phase = 0;
    for (qsizetype i = 0; i < samples.size(); ++i) {
        const double t = double(i) / samples.size();
        phase += 2 * M_PI * (420 - 300 * t) / rate;
        samples[i] = float(.2 * std::sin(phase) * (1 - t) * std::min(1.0, t * 30));
    }
    play(samples);
}

void Sound::stop() {
    for (QProcess *process : std::as_const(m_playing)) {
        process->disconnect(this);
        process->kill();
        process->waitForFinished(200);
        process->deleteLater();
    }
    m_playing.clear();
}

void Sound::play(const QList<float> &samples) {
    if (m_player.isEmpty() || samples.isEmpty())
        return;
    QByteArray pcm(samples.size() * qsizetype(sizeof(qint16)), Qt::Uninitialized);
    auto *out = reinterpret_cast<qint16 *>(pcm.data());
    for (qsizetype i = 0; i < samples.size(); ++i)
        out[i] = qint16(std::clamp(samples[i], -1.f, 1.f) * 32767);

    auto *process = new QProcess(this);
    m_playing << process;
    connect(process, &QProcess::finished, this, [this, process] {
        m_playing.removeOne(process);
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_playing.removeOne(process);
            process->deleteLater();
        }
    });
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    process->start(m_player, {"--playback", "--raw", "--rate", QString::number(rate), "--channels", "1",
                              "--format", "s16", "--latency", "40ms", "-"});
    process->write(pcm);
    process->closeWriteChannel();
}
