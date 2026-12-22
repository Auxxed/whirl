#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QProcess>

// The ticks of a spin, the chord it lands on, and the slide of a card thrown
// away, made here rather than shipped as files. Qt Multimedia takes over a
// second to start on an NVIDIA machine, so a spin's sound is worked out whole,
// ahead of time, and handed to PipeWire's own pw-cat.
class Sound : public QObject {
    Q_OBJECT
    // Without pw-cat there is no sound, and the window shows no sound button.
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    // Tests pass their own player, or one that doesn't exist.
    explicit Sound(QObject *parent = nullptr, const QString &player = "pw-cat");
    ~Sound() override;

    bool available() const { return !m_player.isEmpty(); }

    // A tick for every card that passes the pointer while the reel goes from
    // one position to another, slowing down as Easing.OutQuart does.
    Q_INVOKABLE void spin(double from, double to, int duration, int delay);
    Q_INVOKABLE void land();
    Q_INVOKABLE void toss();
    Q_INVOKABLE void stop();

    // When each card passes, in milliseconds from the start of the slow-down.
    static QList<double> tickTimes(double from, double to, int duration);

private:
    void play(const QList<float> &samples);

    QString m_player;
    QList<QProcess *> m_playing;
};
