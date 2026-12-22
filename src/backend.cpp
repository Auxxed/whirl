#include "backend.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {

// No file name can hold a slash, so no wheel of the user's can take this id.
const QString gamesId = "/games";

bool writeFile(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
}

// The same name always gets the same tint, on every machine.
int tint(const QString &name) {
    uint sum = 7;
    for (const char c : name.toUtf8())
        sum = sum * 31 + uchar(c);
    return int(sum % 7);
}

} // namespace

Backend::Setup Backend::desktop() {
    const QString state = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + "/.local/state");
    return {QDir::homePath(),
            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/whirl",
            state + "/whirl/state.json",
            [] { return QDateTime::currentDateTime(); },
            [](const QString &link) {
                // A bare path is a file; everything else is a link as written.
                return QDesktopServices::openUrl(link.startsWith('/') ? QUrl::fromLocalFile(link) : QUrl(link));
            }};
}

Backend::Backend(Setup setup, QObject *parent)
    : QObject(parent), m_setup(std::move(setup)),
      m_random(m_setup.seed ? QRandomGenerator(m_setup.seed) : QRandomGenerator::securelySeeded()) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(300);
    connect(&m_debounce, &QTimer::timeout, this, &Backend::refresh);
    // A download changes Steam's folder over and over, so don't restart the
    // timer: refresh at most every 300 ms rather than only once it goes quiet.
    const auto soon = [this] {
        if (!m_debounce.isActive())
            m_debounce.start();
    };
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, soon);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, soon);
    load();
    refresh();
}

QString Backend::path(const QString &id) const {
    return m_setup.wheels + "/" + id + ".txt";
}

// An evening runs past midnight, so the date turns at five in the morning.
QString Backend::tonight() const {
    return m_setup.now().addSecs(-5 * 3600).date().toString(Qt::ISODate);
}

QVariantList Backend::wheels() const {
    QVariantList list;
    for (const Wheel &wheel : m_wheels)
        list << QVariantMap{{"id", wheel.id}, {"name", wheel.id == gamesId ? QString() : wheel.id},
                            {"count", wheel.all.size()}, {"editable", wheel.id != gamesId}};
    return list;
}

QVariantList Backend::choices() const {
    QVariantList list;
    for (const Choice &choice : m_choices)
        list << QVariantMap{{"name", choice.name},
                            {"link", choice.link},
                            {"image", choice.image.isEmpty() ? QString() : QUrl::fromLocalFile(choice.image).toString()},
                            {"emoji", choice.emoji},
                            {"tint", tint(choice.name)}};
    return list;
}

void Backend::setMuted(bool muted) {
    if (muted == m_muted)
        return;
    m_muted = muted;
    emit mutedChanged();
    save();
}

void Backend::selectWheel(int index) {
    if (index < 0 || index >= m_wheels.size() || index == m_current)
        return;
    m_current = index;
    m_selected = m_wheels[index].id;
    emit currentChanged();
    updateChoices();
    save();
}

int Backend::pick() {
    if (m_choices.isEmpty())
        return -1;
    // The latest few sit out, up to half the wheel, so the reel never repeats
    // itself back to back but always has at least two to choose from.
    const QStringList history = m_history.value(m_wheels[m_current].id);
    const qsizetype resting = std::min<qsizetype>(5, (m_choices.size() - 1) / 2);
    const QStringList recent = history.mid(std::max<qsizetype>(0, history.size() - resting));
    // With two choices nothing rests, and a fair coin may repeat.
    QList<int> candidates;
    for (int i = 0; i < m_choices.size(); ++i)
        if (!recent.contains(m_choices[i].name))
            candidates << i;
    return candidates[m_random.bounded(int(candidates.size()))];
}

void Backend::landed(const QString &name) {
    if (m_wheels.isEmpty())
        return;
    QStringList &history = m_history[m_wheels[m_current].id];
    history.removeAll(name);
    history << name;
    if (history.size() > 20)
        history.removeFirst();
    save();
}

void Backend::notTonight(const QString &name) {
    if (m_wheels.isEmpty())
        return;
    m_vetoes[m_wheels[m_current].id].insert(name, tonight());
    updateChoices();
    save();
}

void Backend::bringBack() {
    if (m_wheels.isEmpty() || !m_out)
        return;
    m_vetoes.remove(m_wheels[m_current].id);
    updateChoices();
    save();
}

bool Backend::open(const QString &link) {
    if (m_setup.open(link))
        return true;
    emit failed("open", link);
    return false;
}

QString Backend::wheelText(const QString &id) {
    if (id.isEmpty())
        return {};
    QFile file(path(id));
    if (!file.open(QIODevice::ReadOnly)) {
        emit failed("read", file.fileName());
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

bool Backend::saveWheel(const QString &id, const QString &rawName, const QString &text, const QString &original) {
    const QString name = rawName.trimmed();
    if (name.isEmpty() || name.startsWith('.') || name.contains('/')) {
        emit failed("name", name);
        return false;
    }
    if (name != id && QFileInfo::exists(path(name))) {
        emit failed("exists", name);
        return false;
    }
    if (!id.isEmpty()) {
        QFile file(path(id));
        if (file.open(QIODevice::ReadOnly) && QString::fromUtf8(file.readAll()) != original) {
            emit failed("changed", file.fileName());
            return false;
        }
    }
    QByteArray contents = text.toUtf8();
    if (!contents.isEmpty() && !contents.endsWith('\n'))
        contents += '\n';
    if (!writeFile(path(name), contents)) {
        emit failed("save", path(name));
        return false;
    }
    if (!id.isEmpty() && id != name) {
        // The new file is safely written before the old name goes.
        QFile::remove(path(id));
        m_history[name] = m_history.take(id);
        m_vetoes[name] = m_vetoes.take(id);
    }
    m_selected = name;
    refresh();
    save();
    return true;
}

bool Backend::trashWheel(const QString &id) {
    if (!QFile::moveToTrash(path(id))) {
        emit failed("trash", path(id));
        return false;
    }
    m_history.remove(id);
    m_vetoes.remove(id);
    refresh();
    save();
    return true;
}

void Backend::refresh() {
    QList<Wheel> wheels;
    if (const auto games = installedGames(m_setup.home); !games.isEmpty())
        wheels << Wheel{gamesId, games};
    for (const QFileInfo &info : QDir(m_setup.wheels).entryInfoList({"*.txt"}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly)) {
            emit failed("read", info.filePath());
            continue;
        }
        wheels << Wheel{info.completeBaseName(), parseWheel(QString::fromUtf8(file.readAll()), m_setup.home, m_setup.wheels)};
    }

    const QVariantList before = this->wheels();
    const int current = m_current;
    m_wheels = wheels;
    m_current = 0;
    for (int i = 0; i < m_wheels.size(); ++i)
        if (m_wheels[i].id == m_selected)
            m_current = i;
    if (this->wheels() != before)
        emit wheelsChanged();
    if (m_current != current)
        emit currentChanged();
    updateChoices();
    watch();
}

void Backend::updateChoices() {
    QList<Choice> choices;
    int out = 0;
    if (!m_wheels.isEmpty()) {
        const Wheel &wheel = m_wheels[m_current];
        const auto vetoes = m_vetoes.value(wheel.id);
        for (const Choice &choice : wheel.all) {
            if (vetoes.value(choice.name) == tonight())
                ++out;
            else
                choices << choice;
        }
    }
    // Said only when it is so: the window reshuffles its cards on this.
    if (choices == m_choices && out == m_out)
        return;
    m_choices = choices;
    m_out = out;
    emit choicesChanged();
}

void Backend::watch() {
    QStringList wanted = gameSources(m_setup.home);
    // Before the first wheel its folder may not exist, so watch the nearest
    // one that does.
    QString folder = m_setup.wheels;
    while (!QFileInfo::exists(folder) && folder != "/")
        folder = QFileInfo(folder).absolutePath();
    wanted << folder;
    for (const Wheel &wheel : std::as_const(m_wheels))
        if (wheel.id != gamesId)
            wanted << path(wheel.id);
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    for (const QString &path : watched)
        if (!wanted.contains(path))
            m_watcher.removePath(path);
    for (const QString &path : std::as_const(wanted))
        if (!watched.contains(path))
            m_watcher.addPath(path);
}

void Backend::load() {
    QFile file(m_setup.state);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
    m_muted = state.value("muted").toBool();
    m_selected = state.value("wheel").toString();
    const QJsonObject history = state.value("history").toObject();
    for (auto it = history.begin(); it != history.end(); ++it)
        for (const auto &name : it.value().toArray())
            m_history[it.key()] << name.toString();
    const QJsonObject vetoes = state.value("notTonight").toObject();
    for (auto wheel = vetoes.begin(); wheel != vetoes.end(); ++wheel) {
        const QJsonObject names = wheel.value().toObject();
        for (auto it = names.begin(); it != names.end(); ++it)
            if (it.value().toString() == tonight())
                m_vetoes[wheel.key()].insert(it.key(), it.value().toString());
    }
}

void Backend::save() {
    QJsonObject history, vetoes;
    for (auto it = m_history.cbegin(); it != m_history.cend(); ++it)
        if (!it.value().isEmpty())
            history.insert(it.key(), QJsonArray::fromStringList(it.value()));
    for (auto wheel = m_vetoes.cbegin(); wheel != m_vetoes.cend(); ++wheel) {
        QJsonObject names;
        for (auto it = wheel.value().cbegin(); it != wheel.value().cend(); ++it)
            names.insert(it.key(), it.value());
        if (!names.isEmpty())
            vetoes.insert(wheel.key(), names);
    }
    const QJsonObject state{{"muted", m_muted}, {"wheel", m_selected}, {"history", history}, {"notTonight", vetoes}};
    if (!writeFile(m_setup.state, QJsonDocument(state).toJson()))
        emit failed("save", m_setup.state);
}
