#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QRandomGenerator>
#include <QTimer>
#include <QVariantList>
#include <functional>

#include "wheels.h"

// The wheels, what is on them tonight, and which one the reel lands on.
class Backend : public QObject {
    Q_OBJECT
    // Each wheel as {id, name, count, editable}. The games wheel has no name:
    // the window shows a translated one.
    Q_PROPERTY(QVariantList wheels READ wheels NOTIFY wheelsChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    // What the current wheel can land on tonight, as {name, link, image, emoji, tint}.
    Q_PROPERTY(QVariantList choices READ choices NOTIFY choicesChanged)
    Q_PROPERTY(int outTonight READ outTonight NOTIFY choicesChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY mutedChanged)

public:
    // Where everything lives, and the parts a test replaces.
    struct Setup {
        QString home;
        QString wheels;
        QString state;
        std::function<QDateTime()> now;
        std::function<bool(const QString &)> open;
        quint32 seed = 0; // 0 picks a random one.
    };
    static Setup desktop();

    explicit Backend(Setup setup = desktop(), QObject *parent = nullptr);

    QVariantList wheels() const;
    int current() const { return m_current; }
    QVariantList choices() const;
    int outTonight() const { return m_out; }
    bool muted() const { return m_muted; }
    void setMuted(bool muted);

    Q_INVOKABLE void selectWheel(int index);
    // The index in choices to land on, or -1 with nothing to choose from.
    Q_INVOKABLE int pick();
    // The reel stopped on this one, so it sits out the next few spins.
    Q_INVOKABLE void landed(const QString &name);
    // Off this wheel until tomorrow, which starts at five in the morning.
    Q_INVOKABLE void notTonight(const QString &name);
    Q_INVOKABLE void bringBack();
    Q_INVOKABLE bool open(const QString &link);

    Q_INVOKABLE QString wheelText(const QString &id);
    // Saves a wheel's text, under a new name if it changed; an empty id makes
    // a new wheel. `original` is the text the edit started from, so a file
    // changed by another program meanwhile isn't overwritten.
    Q_INVOKABLE bool saveWheel(const QString &id, const QString &name, const QString &text, const QString &original);
    Q_INVOKABLE bool trashWheel(const QString &id);
    Q_INVOKABLE void refresh();

signals:
    void wheelsChanged();
    void currentChanged();
    void choicesChanged();
    void mutedChanged();
    // What went wrong, as a word the window has a translated sentence for.
    void failed(const QString &problem, const QString &detail);

private:
    struct Wheel {
        QString id;
        QList<Choice> all;
    };

    void load();
    void save();
    void updateChoices();
    void watch();
    QString path(const QString &id) const;
    QString tonight() const;

    Setup m_setup;
    QRandomGenerator m_random;
    QList<Wheel> m_wheels;
    QList<Choice> m_choices;
    int m_current = 0;
    int m_out = 0;
    bool m_muted = false;
    QString m_selected;
    QHash<QString, QStringList> m_history;               // wheel → names, latest last
    QHash<QString, QHash<QString, QString>> m_vetoes;    // wheel → name → the evening
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
