#include "wheels.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTextBoundaryFinder>
#include <QtEndian>
#include <algorithm>

namespace {

// Splits a leading emoji off a name. A flag or a family is several code points
// that show as one, so take the whole first grapheme.
QString takeEmoji(QString *name) {
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, *name);
    const qsizetype end = finder.toNextBoundary();
    if (end <= 0)
        return {};
    const QString first = name->left(end);
    const char32_t code = first.toUcs4().value(0);
    const bool emoji = code >= 0x1F000 || (code >= 0x2600 && code <= 0x27BF) || (code >= 0x2B00 && code <= 0x2BFF)
                       || first.contains(QChar(0xFE0F));
    if (!emoji || name->mid(end).trimmed().isEmpty())
        return {};
    *name = name->mid(end).trimmed();
    return first;
}

QString expand(const QString &path, const QString &home) {
    return path.startsWith("~/") ? home + path.mid(1) : path;
}

QByteArray readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The first `"key" "value"` in one of Steam's text files.
QStringList vdfValues(const QString &text, const QString &key) {
    const QRegularExpression entry("\"" + key + "\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"", QRegularExpression::CaseInsensitiveOption);
    QStringList values;
    for (auto it = entry.globalMatch(text); it.hasNext();)
        values << it.next().captured(1).replace("\\\"", "\"").replace("\\\\", "\\");
    return values;
}

QStringList steamRoots(const QString &home) {
    QStringList roots;
    for (const char *path : {"/.local/share/Steam", "/.steam/steam", "/.var/app/com.valvesoftware.Steam/.local/share/Steam"}) {
        const QString root = QFileInfo(home + path).canonicalFilePath();
        if (!root.isEmpty() && !roots.contains(root))
            roots << root;
    }
    return roots;
}

QStringList steamLibraries(const QString &root) {
    QStringList libraries{root};
    for (const QString &path : vdfValues(QString::fromUtf8(readAll(root + "/steamapps/libraryfolders.vdf")), "path")) {
        const QString library = QFileInfo(path).canonicalFilePath();
        if (!library.isEmpty() && !libraries.contains(library))
            libraries << library;
    }
    return libraries;
}

QString firstExisting(const QStringList &paths) {
    for (const QString &path : paths)
        if (QFileInfo::exists(path))
            return path;
    return {};
}

// The upright cover: the user's own pick, or the one Steam downloaded. Steam
// has kept those in three layouts over the years.
QString steamCover(const QString &root, const QString &id) {
    QStringList paths;
    for (const QFileInfo &user : QDir(root + "/userdata").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        for (const char *type : {"png", "jpg", "jpeg", "webp"})
            paths << user.filePath() + "/config/grid/" + id + "p." + type;
    const QString cache = root + "/appcache/librarycache/";
    paths << cache + id + "/library_600x900.jpg" << cache + id + "_library_600x900.jpg";
    for (const QFileInfo &hashed : QDir(cache + id).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        paths << hashed.filePath() + "/library_600x900.jpg" << hashed.filePath() + "/library_capsule.jpg";
    return firstExisting(paths);
}

// Steam installs its own runtimes and tools as if they were games.
bool isSteamTool(const QString &name) {
    static const QRegularExpression tool(
        "^(Proton\\b|Steam Linux Runtime|Steamworks Common|SteamVR\\b|Steam Controller Configs)|Dedicated Server$|\\bSoundtrack$",
        QRegularExpression::CaseInsensitiveOption);
    return tool.match(name).hasMatch();
}

QList<Choice> steamGames(const QString &root) {
    QList<Choice> games;
    for (const QString &library : steamLibraries(root)) {
        const QDir apps(library + "/steamapps");
        for (const QString &file : apps.entryList({"appmanifest_*.acf"}, QDir::Files)) {
            const QString text = QString::fromUtf8(readAll(apps.filePath(file)));
            const QString id = vdfValues(text, "appid").value(0), name = vdfValues(text, "name").value(0);
            // Bit 4 of StateFlags is "fully installed"; without it the game is
            // still downloading, and landing on it would be a cruel joke.
            const bool installed = vdfValues(text, "StateFlags").value(0).toInt() & 4;
            if (id.isEmpty() || name.isEmpty() || !installed || isSteamTool(name))
                continue;
            games << Choice{name, "steam://rungameid/" + id, steamCover(root, id), {}};
        }
    }
    return games;
}

// Games added to Steam by hand live in a small binary file: a type byte, a
// key, and a value, nested, with 0x08 closing each level.
QList<Choice> steamShortcuts(const QString &root) {
    QList<Choice> games;
    for (const QFileInfo &user : QDir(root + "/userdata").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QByteArray data = readAll(user.filePath() + "/config/shortcuts.vdf");
        qsizetype at = 0;
        auto text = [&] {
            const qsizetype end = data.indexOf('\0', at);
            const QByteArray value = data.mid(at, end < 0 ? -1 : end - at);
            at = end < 0 ? data.size() : end + 1;
            return value;
        };
        int depth = 0;
        QString name;
        quint32 id = 0;
        bool hidden = false;
        while (at < data.size()) {
            const char type = data[at++];
            if (type == 0x08) {
                if (--depth == 1 && id && !name.isEmpty() && !hidden)
                    games << Choice{name, "steam://rungameid/" + QString::number((quint64(id) << 32) | 0x02000000),
                                    steamCover(root, QString::number(id)), {}};
                if (depth < 0)
                    break;
                continue;
            }
            const QByteArray key = text().toLower();
            if (type == 0x00) {
                if (++depth == 2) {
                    name.clear();
                    id = 0;
                    hidden = false;
                }
            } else if (type == 0x01) {
                const QByteArray value = text();
                if (depth == 2 && key == "appname")
                    name = QString::fromUtf8(value);
            } else if (type == 0x02) {
                if (at + 4 > data.size())
                    break;
                const quint32 value = qFromLittleEndian<quint32>(data.constData() + at);
                at += 4;
                if (depth == 2 && key == "appid")
                    id = value;
                else if (depth == 2 && key == "ishidden")
                    hidden = value;
            } else {
                break; // A type this file has never had: stop rather than guess.
            }
        }
    }
    return games;
}

QString lutrisFolder(const QString &home) {
    return firstExisting({home + "/.local/share/lutris", home + "/.var/app/net.lutris.Lutris/data/lutris"});
}

QList<Choice> lutrisGames(const QString &home) {
    const QString folder = lutrisFolder(home), database = folder + "/pga.db";
    QList<Choice> games;
    if (folder.isEmpty() || !QFileInfo::exists(database))
        return games;
    const QString connection = "whirl-lutris";
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(database);
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=200");
        if (db.open()) {
            QSqlQuery query(db);
            query.exec("SELECT id, name, slug FROM games WHERE installed = 1 AND name IS NOT NULL");
            while (query.next()) {
                const QString slug = query.value(2).toString();
                QStringList covers;
                for (const char *type : {"jpg", "png", "webp"})
                    covers << folder + "/coverart/" + slug + "." + type;
                games << Choice{query.value(1).toString(), "lutris:rungameid/" + query.value(0).toString(),
                                slug.isEmpty() ? QString() : firstExisting(covers), {}};
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    return games;
}

} // namespace

QList<Choice> parseWheel(const QString &text, const QString &home, const QString &folder) {
    QList<Choice> choices;
    QSet<QString> seen;
    for (const QString &raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        const QStringList parts = line.split('|');
        Choice choice;
        choice.name = parts[0].trimmed();
        choice.emoji = takeEmoji(&choice.name);
        choice.link = expand(parts.value(1).trimmed(), home);
        if (const QString image = expand(parts.value(2).trimmed(), home); !image.isEmpty())
            choice.image = QDir(folder).absoluteFilePath(image);
        // The same name twice would be one choice with double the odds.
        if (choice.name.isEmpty() || seen.contains(choice.name))
            continue;
        seen << choice.name;
        choices << choice;
    }
    return choices;
}

QList<Choice> installedGames(const QString &home) {
    QList<Choice> found;
    for (const QString &root : steamRoots(home))
        found << steamGames(root) << steamShortcuts(root);
    found << lutrisGames(home);

    // A game can be in Steam and Lutris both, spelled a little differently.
    QList<Choice> games;
    QHash<QString, qsizetype> seen;
    for (Choice game : found) {
        game.name.remove(QChar(0x2122)).remove(QChar(0x00AE));
        QString key;
        for (const QChar c : game.name.toCaseFolded())
            if (c.isLetterOrNumber())
                key += c;
        if (const auto it = seen.constFind(key); it != seen.constEnd()) {
            // One may have the cover the other lacks.
            if (games[*it].image.isEmpty())
                games[*it].image = game.image;
            continue;
        }
        seen.insert(key, games.size());
        games << game;
    }
    std::sort(games.begin(), games.end(),
              [](const Choice &a, const Choice &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return games;
}

QStringList gameSources(const QString &home) {
    QStringList paths;
    for (const QString &root : steamRoots(home)) {
        for (const QString &library : steamLibraries(root))
            paths << library + "/steamapps";
        for (const QFileInfo &user : QDir(root + "/userdata").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            paths << user.filePath() + "/config/shortcuts.vdf";
    }
    if (const QString lutris = lutrisFolder(home); !lutris.isEmpty())
        paths << lutris + "/pga.db";
    paths.removeIf([](const QString &path) { return !QFileInfo::exists(path); });
    return paths;
}
