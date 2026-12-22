#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "sound.h"
#include "theme.h"
#include "translator.h"
#include "wheels.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A home, a wheels folder and a state file of the test's own, with a clock it
// can turn and a record of what was opened.
struct Desk {
    QTemporaryDir dir;
    QDateTime now = QDateTime(QDate(2026, 3, 14), QTime(20, 0));
    QStringList opened;
    bool opens = true;

    QString wheel(const QString &name) const { return dir.path() + "/wheels/" + name + ".txt"; }
    bool put(const QString &path, const QByteArray &contents) const {
        QDir().mkpath(QFileInfo(dir.path() + "/" + path).absolutePath());
        return write(dir.path() + "/" + path, contents);
    }
    Backend::Setup setup(quint32 seed = 1) {
        return {dir.path() + "/home", dir.path() + "/wheels", dir.path() + "/state/state.json",
                [this] { return now; },
                [this](const QString &link) { opened << link; return opens; }, seed};
    }
};

QStringList names(const Backend &backend) {
    QStringList list;
    for (const QVariant &choice : backend.choices())
        list << choice.toMap().value("name").toString();
    return list;
}

QByteArray manifest(int id, const char *name, int flags = 4) {
    return QByteArray("\"AppState\"\n{\n\t\"appid\"\t\t\"") + QByteArray::number(id) + "\"\n\t\"name\"\t\t\"" + name
           + "\"\n\t\"StateFlags\"\t\t\"" + QByteArray::number(flags) + "\"\n}\n";
}

} // namespace

class WhirlTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void wheelLinesParse() {
        const auto choices = parseWheel("# a note\n"
                                        "🍝 Pasta | https://example.com/#pasta | ~/pasta.jpg\n"
                                        "\n"
                                        "  Leftovers  \n"
                                        "👨‍👩‍👧 Family film | ~/film.mkv\r\n"
                                        "Pasta | https://example.com/again\n"
                                        "🎲\n",
                                        "/home/me", "/wheels");
        QCOMPARE(choices.size(), 4);
        QCOMPARE(choices[0], (Choice{"Pasta", "https://example.com/#pasta", "/home/me/pasta.jpg", "🍝"}));
        QCOMPARE(choices[1], (Choice{"Leftovers", "", "", ""}));
        // Several code points that show as one stay together.
        QCOMPARE(choices[2], (Choice{"Family film", "/home/me/film.mkv", "", "👨‍👩‍👧"}));
        // An emoji on its own is the name.
        QCOMPARE(choices[3], (Choice{"🎲", "", "", ""}));
    }

    void gamesComeFromSteamAndLutris() {
        Desk desk;
        const QString steam = "home/.local/share/Steam/";
        QVERIFY(desk.put(steam + "steamapps/libraryfolders.vdf",
                         "\"libraryfolders\" { \"0\" { \"path\" \"" + desk.dir.path().toUtf8() + "/disk\" } }"));
        QVERIFY(desk.put(steam + "steamapps/appmanifest_10.acf", manifest(10, "Zebra Racer™")));
        QVERIFY(desk.put(steam + "steamapps/appmanifest_11.acf", manifest(11, "Proton Experimental")));
        QVERIFY(desk.put(steam + "steamapps/appmanifest_12.acf", manifest(12, "Half Downloaded", 1026)));
        QVERIFY(desk.put("disk/steamapps/appmanifest_13.acf", manifest(13, "Alpha Quest")));
        QVERIFY(desk.put(steam + "appcache/librarycache/13/abc/library_600x900.jpg", "x"));
        // The user's own cover wins over Steam's.
        QVERIFY(desk.put(steam + "appcache/librarycache/10/library_600x900.jpg", "x"));
        QVERIFY(desk.put(steam + "userdata/1/config/grid/10p.png", "x"));

        // Two games added to Steam by hand, one of them hidden.
        QByteArray shortcuts;
        const auto field = [&](const char *key, const QByteArray &value) { shortcuts += '\1' + QByteArray(key) + '\0' + value + '\0'; };
        const auto number = [&](const char *key, quint32 value) {
            shortcuts += '\2' + QByteArray(key) + '\0';
            for (int i = 0; i < 4; ++i)
                shortcuts += char(value >> (8 * i));
        };
        shortcuts += QByteArray("\0shortcuts\0", 11);
        for (int i = 0; i < 2; ++i) {
            shortcuts += '\0' + QByteArray::number(i) + '\0';
            number("appid", 3000000000u + i);
            field("AppName", i ? "Secret" : "My Own Game");
            number("IsHidden", i);
            shortcuts += '\0' + QByteArray("tags") + '\0';
            field("0", "favorite");
            shortcuts += "\x08\x08";
        }
        shortcuts += "\x08\x08";
        QVERIFY(desk.put(steam + "userdata/1/config/shortcuts.vdf", shortcuts));

        QVERIFY(desk.put("home/.local/share/lutris/coverart/zebra-racer.jpg", "x"));
        QVERIFY(desk.put("home/.local/share/lutris/coverart/my-own-game.jpg", "x"));
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "test");
            db.setDatabaseName(desk.dir.path() + "/home/.local/share/lutris/pga.db");
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("CREATE TABLE games (id INTEGER PRIMARY KEY, name TEXT, slug TEXT, installed INTEGER)"));
            QVERIFY(query.exec("INSERT INTO games VALUES (1, 'ZEBRA racer', 'zebra-racer', 1), (2, 'Moon Base', 'moon-base', 1),"
                               " (3, 'Gone', 'gone', 0), (4, 'My Own Game', 'my-own-game', 1)"));
        }
        QSqlDatabase::removeDatabase("test");

        const QString home = desk.dir.path() + "/home";
        const auto games = installedGames(home);
        QStringList found;
        for (const Choice &game : games)
            found << game.name;
        QCOMPARE(found, (QStringList{"Alpha Quest", "Moon Base", "My Own Game", "Zebra Racer"}));
        QCOMPARE(games[0].link, QString("steam://rungameid/13"));
        QVERIFY(games[0].image.endsWith("/13/abc/library_600x900.jpg"));
        QCOMPARE(games[1].link, QString("lutris:rungameid/2"));
        QCOMPARE(games[2].link, "steam://rungameid/" + QString::number((quint64(3000000000u) << 32) | 0x02000000));
        // Steam has no cover for this one, but Lutris does.
        QVERIFY(games[2].image.endsWith("/coverart/my-own-game.jpg"));
        QVERIFY(games[3].image.endsWith("/grid/10p.png"));
    }

    void picksNeverRepeatWhileThereIsAChoice() {
        Desk desk;
        QVERIFY(desk.put("wheels/Dinner.txt", "A\nB\nC\nD\nE\n"));
        Backend backend(desk.setup());
        QCOMPARE(names(backend), (QStringList{"A", "B", "C", "D", "E"}));
        QStringList landed;
        for (int i = 0; i < 200; ++i) {
            const int index = backend.pick();
            QVERIFY(index >= 0 && index < 5);
            const QString name = names(backend)[index];
            // The last two sit out on a wheel of five.
            QVERIFY(!landed.mid(std::max<qsizetype>(0, landed.size() - 2)).contains(name));
            landed << name;
            backend.landed(name);
        }
        for (const QString &name : names(backend))
            QVERIFY2(landed.count(name) > 20, qPrintable(name));
    }

    void aCoinIsFair() {
        Desk desk;
        QVERIFY(desk.put("wheels/Coin.txt", "Heads\nTails\n"));
        Backend backend(desk.setup());
        int heads = 0;
        for (int i = 0; i < 400; ++i) {
            const int index = backend.pick();
            backend.landed(names(backend)[index]);
            heads += index == 0;
        }
        QVERIFY2(heads > 150 && heads < 250, qPrintable(QString::number(heads)));
    }

    void notTonightLastsUntilFive() {
        Desk desk;
        QVERIFY(desk.put("wheels/Dinner.txt", "A\nB\n"));
        {
            Backend backend(desk.setup());
            backend.notTonight("A");
            QCOMPARE(names(backend), QStringList{"B"});
            QCOMPARE(backend.outTonight(), 1);
            backend.notTonight("B");
            QCOMPARE(backend.pick(), -1);
            backend.bringBack();
            QCOMPARE(names(backend).size(), 2);
            backend.notTonight("A");
        }
        // Past midnight, in a new window, it's still tonight.
        desk.now = QDateTime(QDate(2026, 3, 15), QTime(4, 0));
        Backend later(desk.setup());
        QCOMPARE(names(later), QStringList{"B"});
        desk.now = QDateTime(QDate(2026, 3, 15), QTime(6, 0));
        later.refresh();
        QCOMPARE(names(later).size(), 2);
        QCOMPARE(later.outTonight(), 0);
    }

    void wheelsSaveRenameAndRefuse() {
        Desk desk;
        Backend backend(desk.setup());
        QSignalSpy failed(&backend, &Backend::failed);
        QVERIFY(backend.wheels().isEmpty());
        QCOMPARE(backend.pick(), -1);

        QVERIFY(backend.saveWheel("", " Dinner ", "Tacos", ""));
        QCOMPARE(backend.wheelText("Dinner"), QString("Tacos\n"));
        QCOMPARE(names(backend), QStringList{"Tacos"});

        for (const char *name : {"", "  ", "a/b", ".hidden"})
            QVERIFY(!backend.saveWheel("", name, "x", ""));
        QCOMPARE(failed.takeLast().value(0).toString(), QString("name"));
        QVERIFY(!backend.saveWheel("", "Dinner", "x", ""));
        QCOMPARE(failed.takeLast().value(0).toString(), QString("exists"));

        // What was turned down follows the wheel to its new name.
        backend.notTonight("Tacos");
        QVERIFY(backend.saveWheel("Dinner", "Supper", "Tacos\nSoup\n", "Tacos\n"));
        QVERIFY(!QFile::exists(desk.wheel("Dinner")));
        QCOMPARE(names(backend), QStringList{"Soup"});

        // Another program's change isn't written over.
        QVERIFY(write(desk.wheel("Supper"), "Theirs\n"));
        QVERIFY(!backend.saveWheel("Supper", "Supper", "Mine\n", "Tacos\nSoup\n"));
        QCOMPARE(failed.takeLast().value(0).toString(), QString("changed"));
        QCOMPARE(backend.wheelText("Supper"), QString("Theirs\n"));

        QVERIFY(!backend.trashWheel("Nothing"));
        QCOMPARE(failed.takeLast().value(0).toString(), QString("trash"));
    }

    void wheelsFollowTheirFiles() {
        Desk desk;
        Backend backend(desk.setup());
        QSignalSpy changed(&backend, &Backend::choicesChanged);
        // The folder doesn't exist yet, and appears with a wheel in it.
        QVERIFY(desk.put("wheels/Films.txt", "One\n"));
        QTRY_COMPARE(names(backend), QStringList{"One"});
        QVERIFY(desk.put("wheels/Films.txt", "One\nTwo\n"));
        QTRY_COMPARE(names(backend), (QStringList{"One", "Two"}));
        // Nothing new, nothing said: the window reshuffles on this signal.
        changed.clear();
        backend.refresh();
        QCOMPARE(changed.size(), 0);
    }

    void openingReportsFailure() {
        Desk desk;
        Backend backend(desk.setup());
        QSignalSpy failed(&backend, &Backend::failed);
        QVERIFY(backend.open("steam://rungameid/10"));
        QCOMPARE(desk.opened, QStringList{"steam://rungameid/10"});
        desk.opens = false;
        QVERIFY(!backend.open("nope:"));
        QCOMPARE(failed.value(0).value(0).toString(), QString("open"));
    }

    void ticksSlowDown() {
        const auto times = Sound::tickTimes(0.2, 40.3, 4000);
        QCOMPARE(times.size(), 40);
        QVERIFY(times.first() > 0 && times.last() < 4000);
        for (int i = 2; i < times.size(); ++i)
            QVERIFY(times[i] - times[i - 1] > times[i - 1] - times[i - 2]);
        // Without a player there is no sound, and no trouble either.
        Sound silent(nullptr, "no-such-player");
        QVERIFY(!silent.available());
        silent.land();
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Desk desk;
        QVERIFY(desk.put("wheels/Coin.txt", "Heads\nTails\n"));
        QVERIFY(desk.put("wheels/Dinner.txt", "🍝 Pasta | https://example.com/pasta\n🌮 Tacos | https://example.com/tacos\n"
                                              "🍲 Soup | https://example.com/soup\n"));
        Backend backend(desk.setup());
        Sound sound(nullptr, "true");

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("sound", &sound);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *root = window->contentItem();
        auto *reel = item(root, "reel");
        auto *name = item(root, "name");
        const auto mode = [&] { return reel->property("mode").toString(); };
        QCOMPARE(mode(), QString("idle"));

        // The number keys and arrows change wheels.
        QTest::keyClick(window, Qt::Key_2);
        QCOMPARE(backend.current(), 1);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.current(), 0);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(backend.current(), 1);

        // Space spins and a second one hurries; the pick opens with Enter.
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(mode(), QString("spinning"));
        QVERIFY(!item(root, "open")->isVisible());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(mode(), QString("landed"), 2000);
        const QString pick = name->property("text").toString();
        QVERIFY(names(backend).contains(pick));
        QVERIFY(item(root, "chosen"));
        QVERIFY(item(root, "open")->isVisible());

        // Not tonight: it's off the wheel, and the reel goes again by itself.
        QTest::keyClick(window, Qt::Key_V);
        QTRY_COMPARE_WITH_TIMEOUT(mode(), QString("spinning"), 2000);
        QCOMPARE(names(backend).size(), 2);
        QVERIFY(!names(backend).contains(pick));
        // A whole spin, unhurried, ends exactly on a card.
        QTRY_COMPARE_WITH_TIMEOUT(mode(), QString("landed"), 8000);
        QCOMPARE(reel->property("position").toDouble(), double(reel->property("target").toInt()));
        QVERIFY(name->property("text").toString() != pick);
        QCOMPARE(item(root, "footer")->property("text").toString(), QString("2 choices · 1 out until tomorrow, U brings it back"));
        QTest::keyClick(window, Qt::Key_U);
        QCOMPARE(names(backend).size(), 3);

        // A new wheel, typed in. Single keys type here rather than act.
        auto *editor = window->findChild<QObject *>("editor");
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(editor->property("opened").toBool());
        for (const char c : QByteArray("Quiz"))
            QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        for (const char c : QByteArray("Vines"))
            QTest::keyClick(window, c);
        // Escape asks before losing it, and a second Escape goes back.
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(editor->property("asking").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!editor->property("asking").toBool());
        QTest::keyClick(window, Qt::Key_Return, Qt::ControlModifier);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QCOMPARE(names(backend), QStringList{"Vines"});
        QCOMPARE(name->property("text").toString(), QString("Vines"));

        // The pick opens, and that's what the app was for.
        QTest::keyClick(window, Qt::Key_2);
        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE_WITH_TIMEOUT(mode(), QString("landed"), 2000);
        desk.opens = false; // So the window reports it and stays for the rest.
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(desk.opened.size(), 1);
        QVERIFY(desk.opened[0].startsWith("https://example.com/"));

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(WhirlTests)
#include "whirl_tests.moc"
