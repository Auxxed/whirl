#pragma once

#include <QList>
#include <QString>

// One thing the reel can land on. The link opens it (a game, a page, a file)
// and may be empty; the image is a local file, and without one the card shows
// the emoji or the name's first letter.
struct Choice {
    QString name;
    QString link;
    QString image;
    QString emoji;

    bool operator==(const Choice &other) const {
        return name == other.name && link == other.link && image == other.image && emoji == other.emoji;
    }
};

// A wheel file is plain text, one choice per line:
//
//     🍝 Pasta night | https://example.com/pasta | ~/Pictures/pasta.jpg
//
// Everything after the name is optional, and lines starting with # are notes.
QList<Choice> parseWheel(const QString &text, const QString &home, const QString &folder);

// Installed games, read from Steam's and Lutris's own files without changing
// them and without asking either to run. Sorted by name, each game once.
QList<Choice> installedGames(const QString &home);

// The files and folders whose changes mean the installed games changed.
QStringList gameSources(const QString &home);
