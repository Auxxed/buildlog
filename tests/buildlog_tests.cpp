#include <QDir>
#include <QJsonArray>
#include <QProcess>
#include <QSignalSpy>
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
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "scanner.h"
#include "theme.h"
#include "translator.h"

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


// Git with a fixed identity and date, reading no user or system config
// (initTestCase turns those off for the whole process).
QString gitIn(const QString &dir, const QStringList &args, const QString &date = {}, const QString &name = "Ada") {
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString email = name.toLower() + "@example.com";
    env.insert("GIT_AUTHOR_NAME", name);
    env.insert("GIT_AUTHOR_EMAIL", email);
    env.insert("GIT_COMMITTER_NAME", name);
    env.insert("GIT_COMMITTER_EMAIL", email);
    if (!date.isEmpty()) {
        env.insert("GIT_AUTHOR_DATE", date);
        env.insert("GIT_COMMITTER_DATE", date);
    }
    process.setProcessEnvironment(env);
    process.start("git", QStringList{"-C", dir} + args);
    process.waitForFinished(30000);
    if (process.exitCode() != 0)
        qWarning() << "git" << args << process.readAllStandardError();
    return QString::fromUtf8(process.readAllStandardOutput());
}

// Writes a file and commits everything, by `name` at `date` (local time).
void commit(const QString &dir, const QString &file, const QByteArray &contents, const QString &subject,
            const QString &date = {}, const QString &name = "Ada") {
    QDir().mkpath(QFileInfo(dir + '/' + file).absolutePath());
    write(dir + '/' + file, contents);
    gitIn(dir, {"add", "-A"});
    gitIn(dir, {"commit", "-q", "-m", subject}, date, name);
}

QString newRepo(const QString &dir) {
    QDir().mkpath(dir);
    gitIn(dir, {"init", "-q", "-b", "main"});
    return QFileInfo(dir).canonicalFilePath();
}

// A bare repo next to `dir` as its origin, with main pushed to it.
void addRemote(const QString &dir, const QString &bare) {
    gitIn(QFileInfo(bare).absolutePath(), {"init", "-q", "--bare", bare});
    gitIn(dir, {"remote", "add", "origin", bare});
    gitIn(dir, {"push", "-q", "origin", "main"});
}

QString writeConfig(const QString &dir, const QStringList &roots, const QStringList &authors = {"ada"}) {
    QJsonObject config{{"roots", QJsonArray::fromStringList(roots)}};
    if (!authors.isEmpty())
        config.insert("authors", QJsonArray::fromStringList(authors));
    const QString path = dir + "/buildlog/config.json";
    QDir().mkpath(dir + "/buildlog");
    write(path, QJsonDocument(config).toJson());
    return path;
}

QString stamp(const QDateTime &when) { return when.toString("yyyy-MM-dd HH:mm:ss"); }

// A fake terminal launcher in its own folder, put first on PATH, that notes
// how it was called.
QString fakeLaunchers(const QString &directory) {
    for (const char *name : {"uwsm-app", "xdg-terminal-exec"}) {
        const QString command = directory + '/' + name;
        write(command, "#!/bin/bash\necho \"$*\" >> '" + directory.toUtf8() + "/launched'\n");
        QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    return directory + "/launched";
}

QString readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

} // namespace

class BuildLogTests : public QObject {
    Q_OBJECT

private slots:

    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // Neither the tests' git nor the scanner's may read the user's own
        // config: their identity would make every test repo theirs.
        qputenv("GIT_CONFIG_GLOBAL", "/dev/null");
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
    }

    void weeksStartOnMonday() {
        const QDateTime monday(QDate(2026, 11, 23), QTime(0, 0));
        QCOMPARE(Scanner::weekStart(QDate(2026, 11, 25), 0), monday);
        QCOMPARE(Scanner::weekStart(QDate(2026, 11, 23), 0), monday);
        QCOMPARE(Scanner::weekStart(QDate(2026, 11, 29), 0), monday);
        QCOMPARE(Scanner::weekStart(QDate(2026, 11, 25), -1), monday.addDays(-7));
        QCOMPARE(Scanner::weekStart(QDate(2026, 12, 1), -1), monday);
    }

    void findsEachRepoOnceTwoFoldersDown() {
        QTemporaryDir dir, outside;
        const QString root = dir.path();
        const QString a = newRepo(root + "/a");
        commit(a, "a.txt", "a\n", "Start");
        const QString b = newRepo(root + "/group/b");
        newRepo(root + "/group/c/too-deep");
        newRepo(root + "/node_modules/skipped");
        newRepo(root + "/.hidden/skipped");
        // A symlinked copy and a worktree are the same repository.
        QVERIFY(QFile::link(a, root + "/link"));
        gitIn(a, {"worktree", "add", "-q", root + "/group/a-worktree"});

        ScanSettings settings = ScanSettings::defaults();
        settings.roots = {root, outside.path() + "/missing"};
        QCOMPARE(Scanner::findRepos(settings), (QStringList{a, b}));
    }

    void namesProjects() {
        QTemporaryDir dir;
        ScanSettings settings = ScanSettings::defaults();
        QDir().mkpath(dir.path() + "/auxxed.lights");
        write(dir.path() + "/auxxed.lights/manifest.json", R"({"name": "Lights"})");
        QDir().mkpath(dir.path() + "/game");
        write(dir.path() + "/game/README.md", "Intro\n\n# **Graveyard** Shift\n");
        QDir().mkpath(dir.path() + "/my-cool_app");
        QCOMPARE(Scanner::projectName(dir.path() + "/auxxed.lights", settings), QString("Lights"));
        QCOMPARE(Scanner::projectName(dir.path() + "/game", settings), QString("Graveyard Shift"));
        QCOMPARE(Scanner::projectName(dir.path() + "/my-cool_app", settings), QString("My Cool App"));
        settings.names.insert("game", "Night Shift");
        QCOMPARE(Scanner::projectName(dir.path() + "/game", settings), QString("Night Shift"));

        QCOMPARE(Scanner::webUrl("git@github.com:Auxxed/buildlog.git"), QString("https://github.com/Auxxed/buildlog"));
        QCOMPARE(Scanner::webUrl("https://token@github.com/omacom/omacut.git"), QString("https://github.com/omacom/omacut"));
        QCOMPARE(Scanner::webUrl("/srv/git/local.git"), QString());
    }

    void readsTheWeek() {
        QTemporaryDir dir;
        const QString repo = newRepo(dir.path() + "/work/tally");
        const QDateTime start(QDate(2026, 11, 16), QTime(0, 0));
        commit(repo, "old.txt", "x\n", "Two weeks back", stamp(start.addDays(-10)));
        commit(repo, "before.txt", "x\n", "The week before", stamp(start.addDays(-2)));
        commit(repo, "app.txt", "one\ntwo\nthree\n", "Count things", stamp(start.addSecs(10 * 3600)));
        addRemote(repo, dir.path() + "/tally.git");
        commit(repo, "yarn.lock", "1\n2\n3\n4\n", "Bob's change", stamp(start.addDays(1)), "Bob");
        commit(repo, "app.txt", "one\n2\nthree\nfour\n", "Ship it (1.2.0)", stamp(start.addDays(2).addSecs(3600)));
        commit(repo, "next.txt", "x\n", "Next week", stamp(start.addDays(8)));

        ScanSettings settings = ScanSettings::defaults();
        settings.roots = {dir.path() + "/work"};
        settings.authors = {"ADA@example"};
        const ScanResult result = Scanner::scanAll(settings, start, start.addDays(7));
        QCOMPARE(result.repos.size(), 1);
        const RepoReport &report = result.repos.first();
        QCOMPARE(report.commits.size(), 2);
        QCOMPARE(report.commits[0].subject, QString("Count things"));
        QCOMPARE(report.commits[0].adds, 3);
        QVERIFY(report.commits[0].pushed);
        QCOMPARE(report.commits[1].adds, 2);
        QCOMPARE(report.commits[1].dels, 1);
        QVERIFY(!report.commits[1].pushed);
        QCOMPARE(report.previousCommits, 1);
        QCOMPARE(report.versions.size(), 1);
        QCOMPARE(report.versions.first().version, QString("1.2.0"));

        const QVariantMap week = Scanner::week(result, start);
        QCOMPARE(week["commits"].toInt(), 2);
        QCOMPARE(week["adds"].toInt(), 5);
        QCOMPARE(week["previous"].toInt(), 1);
        QCOMPARE(week["activeDays"].toInt(), 2);
        const QVariantList days = week["days"].toList();
        QCOMPARE(days.size(), 7);
        QCOMPARE(days[0].toMap()["commits"].toInt(), 1);
        QCOMPARE(days[1].toMap()["commits"].toInt(), 0);
        QCOMPARE(days[2].toMap()["commits"].toInt(), 1);
        const QVariantMap project = week["projects"].toList().first().toMap();
        QCOMPARE(project["name"].toString(), QString("Tally"));
        QCOMPARE(project["log"].toList().first().toMap()["subject"].toString(), QString("Ship it (1.2.0)"));
        QCOMPARE(project["days"].toInt(), 2);
    }

    void findsLooseEnds() {
        QTemporaryDir dir, elsewhere;
        const QString root = dir.path() + "/work";
        const QString repo = newRepo(root + "/kept");
        commit(repo, "a.txt", "a\n", "Start");
        addRemote(repo, dir.path() + "/kept.git");
        // Stashed work, a merged branch, an unmerged one, a worktree with a change.
        write(repo + "/a.txt", "stashed\n");
        gitIn(repo, {"stash", "-q"});
        gitIn(repo, {"branch", "merged"});
        gitIn(repo, {"checkout", "-q", "-b", "feature"});
        commit(repo, "feature.txt", "f\n", "A feature");
        gitIn(repo, {"checkout", "-q", "main"});
        gitIn(repo, {"worktree", "add", "-q", elsewhere.path() + "/wt", "-b", "side"});
        write(elsewhere.path() + "/wt/a.txt", "changed in the worktree\n");
        // On main: one commit not pushed, one file changed, one new.
        commit(repo, "b.txt", "b\n", "Not pushed yet");
        write(repo + "/a.txt", "edited\n");
        write(repo + "/new.txt", "new\n");

        const QString clean = newRepo(root + "/clean");
        commit(clean, "a.txt", "a\n", "Start");
        addRemote(clean, dir.path() + "/clean.git");
        const QString local = newRepo(root + "/local");
        commit(local, "a.txt", "a\n", "Start");
        commit(local, "b.txt", "b\n", "More");
        const QString fresh = newRepo(root + "/fresh");
        write(fresh + "/idea.txt", "idea\n");

        ScanSettings settings = ScanSettings::defaults();
        settings.roots = {root};
        settings.authors = {"ada"};
        const QDateTime start = Scanner::weekStart(QDate::currentDate(), 0);
        const ScanResult result = Scanner::scanAll(settings, start, start.addDays(7));
        QCOMPARE(result.repos.size(), 4);
        auto find = [&](const QString &path) {
            return *std::find_if(result.repos.begin(), result.repos.end(),
                                 [&](const RepoReport &r) { return r.path == path; });
        };

        const RepoReport kept = find(repo);
        QCOMPARE(kept.branch, QString("main"));
        QCOMPARE(kept.changes.size(), 2);
        QCOMPARE(kept.changes[0].code, QString("modified"));
        QCOMPARE(kept.changes[1].code, QString("untracked"));
        QCOMPARE(kept.changes[1].path, QString("new.txt"));
        QCOMPARE(kept.unpushedTotal, 1);
        QCOMPARE(kept.unpushed.first().subject, QString("Not pushed yet"));
        QCOMPARE(kept.branches.size(), 1);
        QCOMPARE(kept.branches.first().name, QString("feature"));
        QCOMPARE(kept.branches.first().unmerged, 1);
        QCOMPARE(kept.branches.first().unpushed, 1);
        QCOMPARE(kept.stashes, 1);
        QCOMPARE(kept.worktrees.size(), 1);
        QCOMPARE(kept.worktrees.first().branch, QString("side"));
        QCOMPARE(kept.worktrees.first().changed, 1);
        QVERIFY(!kept.noRemote);

        QVERIFY(!find(clean).hasLooseEnds());
        QVERIFY(find(local).noRemote);
        QCOMPARE(find(local).totalCommits, 2);
        QVERIFY(find(local).hasLooseEnds());
        QVERIFY(find(fresh).noCommits);
        QCOMPARE(find(fresh).changes.size(), 1);

        // Most at risk first; the clean repo isn't listed.
        const QVariantList loose = Scanner::looseEnds(result);
        QCOMPARE(loose.size(), 3);
        QCOMPARE(loose.first().toMap()["path"].toString(), repo);
        QStringList sections;
        for (const QVariant &row : loose.first().toMap()["rows"].toList())
            if (row.toMap()["type"] == "section")
                sections << row.toMap()["key"].toString();
        QCOMPARE(sections, (QStringList{"changes", "unpushed", "branches", "worktrees", "stashes"}));
        const QVariantMap noRemote = loose[1].toMap()["rows"].toList().first().toMap();
        QVERIFY(noRemote["key"] == "noRemote" || noRemote["key"] == "noCommits");
    }

    void countsOnlyThisMachinesIdentities() {
        // No authors set: Ada set up her identity in her repo, while the
        // plugin cloned from Bob carries none, so it isn't hers.
        QTemporaryDir dir;
        const QString mine = newRepo(dir.path() + "/mine");
        gitIn(mine, {"config", "user.name", "Ada"});
        commit(mine, "a.txt", "a\n", "Mine");
        const QString cloned = newRepo(dir.path() + "/cloned");
        commit(cloned, "a.txt", "a\n", "Bob's", {}, "Bob");

        ScanSettings settings = ScanSettings::defaults();
        settings.roots = {dir.path()};
        const QDateTime start = Scanner::weekStart(QDate::currentDate(), 0);
        const ScanResult result = Scanner::scanAll(settings, start, start.addDays(7));
        QCOMPARE(result.repos.size(), 1);
        QCOMPARE(result.repos.first().path, mine);
    }

    void settingsComeFromTheConfigFile() {
        QTemporaryDir dir;
        QString problem;
        QCOMPARE(ScanSettings::load(dir.path() + "/none.json", &problem).roots, ScanSettings::defaults().roots);
        QVERIFY(problem.isEmpty());

        const QString config = writeConfig(dir.path(), {"~/Code"}, {"me"});
        const ScanSettings settings = ScanSettings::load(config, &problem);
        QCOMPARE(settings.roots, QStringList{"~/Code"});
        QCOMPARE(settings.authors, QStringList{"me"});
        QCOMPARE(settings.skip, ScanSettings::defaults().skip);

        write(config, "not json");
        ScanSettings::load(config, &problem);
        QCOMPARE(problem, QString("bad-config"));
    }

    void backendScansOffTheGuiThread() {
        QTemporaryDir dir;
        const QString repo = newRepo(dir.path() + "/work/tally");
        commit(repo, "a.txt", "a\n", "Today");
        Backend backend(writeConfig(dir.path(), {dir.path() + "/work"}));
        QSignalSpy results(&backend, &Backend::resultsChanged);

        backend.refresh();
        QVERIFY(backend.scanning());
        QTRY_VERIFY(backend.ready());
        QVERIFY(!backend.scanning());
        QCOMPARE(backend.week()["commits"].toInt(), 1);
        QCOMPARE(backend.looseEnds().size(), 1);
        QCOMPARE(backend.problem(), QString());

        // A fresh scan isn't repeated when the window comes back.
        backend.refreshIfStale();
        QVERIFY(!backend.scanning());

        backend.previousWeek();
        QCOMPARE(backend.weekOffset(), -1);
        QCOMPARE(backend.weekStart(), Scanner::weekStart(QDate::currentDate(), -1));
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.week()["commits"].toInt(), 0);
        QCOMPARE(backend.week()["previous"].toInt(), 0);
        backend.nextWeek();
        backend.nextWeek();  // never past this week
        QTRY_VERIFY(!backend.scanning());
        QCOMPARE(backend.weekOffset(), 0);
        QCOMPARE(backend.week()["commits"].toInt(), 1);
    }

    void backendOpensATerminalInTheRepo() {
        QTemporaryDir dir, bin;
        const QString launched = fakeLaunchers(bin.path());
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", bin.path().toUtf8() + ':' + path);
        Backend backend(dir.path() + "/none.json");
        QVERIFY(backend.openTerminal(dir.path()));
        QTRY_COMPARE(readAll(launched).trimmed(), "-- " + bin.path() + "/xdg-terminal-exec --dir=" + dir.path());
        QVERIFY(!backend.openTerminal(dir.path() + "/missing"));
        QVERIFY(!backend.openWeb("file:///etc/passwd"));
        qputenv("PATH", path);
    }

    void commandLineNeedsNoDisplay() {
        QTemporaryDir dir;
        const QString repo = newRepo(dir.path() + "/work/tally");
        commit(repo, "a.txt", "a\n", "Today");
        writeConfig(dir.path(), {dir.path() + "/work"});

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("XDG_CONFIG_HOME", dir.path());
        // A window here would abort: no display at all.
        for (const char *name : {"QT_QPA_PLATFORM", "WAYLAND_DISPLAY", "DISPLAY"})
            env.remove(name);
        auto run = [&](const QStringList &args, int *code) {
            QProcess process;
            process.setProcessEnvironment(env);
            process.start(BUILDLOG_BINARY, args);
            process.waitForFinished(30000);
            *code = process.exitCode();
            return process.readAllStandardOutput();
        };
        int code = -1;
        const QJsonObject loose = QJsonDocument::fromJson(run({"loose", "--json"}, &code)).object();
        QCOMPARE(code, 0);
        QCOMPARE(loose["repoCount"].toInt(), 1);
        QCOMPARE(loose["looseEnds"].toArray().first().toObject()["noRemote"].toBool(), true);
        const QJsonObject week = QJsonDocument::fromJson(run({"week", "--json"}, &code)).object();
        QCOMPARE(code, 0);
        QCOMPARE(week["commits"].toInt(), 1);
        QVERIFY(run({"week"}, &code).contains("Tally"));
        QCOMPARE(code, 0);
        QVERIFY(run({"--version"}, &code).startsWith("buildlog "));
        run({"bogus"}, &code);
        QCOMPARE(code, 1);
        run({"week", "--weeks-ago", "soon"}, &code);
        QCOMPARE(code, 1);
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


    void windowShowsTheWeekAndTheLooseEnds() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir, bin;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        const QString repo = newRepo(dir.path() + "/work/tally");
        commit(repo, "a.txt", "a\n", "Count things");
        Backend backend(writeConfig(dir.path(), {dir.path() + "/work"}));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTRY_VERIFY(backend.ready());

        auto *root = window->contentItem();
        QCOMPARE(item(root, "weekTitle")->property("text").toString(), QString("This week"));
        auto *projects = item(root, "projectList");
        QTRY_COMPARE(projects->property("count").toInt(), 1);
        QTRY_COMPARE(projects->property("currentIndex").toInt(), 0);
        QCOMPARE(item(root, "commitList")->property("count").toInt(), 1);
        QCOMPARE(item(root, "commitTile")->property("value").toString(), QString("1"));
        QVERIFY(projects->isVisible());

        // Tab shows the loose ends: the repo has no remote.
        QTest::keyClick(window, Qt::Key_Tab);
        auto *loose = item(root, "looseList");
        QTRY_VERIFY(loose->isVisible());
        QCOMPARE(loose->property("count").toInt(), 1);
        QTRY_COMPARE(item(root, "looseRows")->property("count").toInt(), 1);
        QCOMPARE(item(root, "looseSummary")->property("text").toString(),
                 QString("1 of 1 repos has something not committed, pushed or merged."));

        // Enter opens a terminal in the selected repo.
        const QString launched = fakeLaunchers(bin.path());
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", bin.path().toUtf8() + ':' + path);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(readAll(launched).contains("--dir=" + repo));
        qputenv("PATH", path);

        // Left goes back a week, T comes back.
        QTest::keyClick(window, Qt::Key_1);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(backend.weekOffset(), -1);
        QCOMPARE(item(root, "weekTitle")->property("text").toString(), QString("Last week"));
        QTRY_VERIFY(!backend.scanning());
        QTRY_VERIFY(item(root, "weekEmpty")->isVisible());
        QTest::keyClick(window, Qt::Key_T);
        QCOMPARE(backend.weekOffset(), 0);
        QTRY_VERIFY(!backend.scanning());
        QTRY_VERIFY(projects->isVisible());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowSaysWhenThereAreNoRepos() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        QDir().mkpath(dir.path() + "/empty");
        Backend backend(writeConfig(dir.path(), {dir.path() + "/empty"}));

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_VERIFY(backend.ready());
        auto *title = item(window->contentItem(), "problemTitle");
        QTRY_VERIFY(title->isVisible());
        QCOMPARE(title->property("text").toString(), QString("No git repos found"));
        QCoreApplication::removeTranslator(&translator);
    }
};


QTEST_MAIN(BuildLogTests)
#include "buildlog_tests.moc"
