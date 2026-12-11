#include "cli.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include "scanner.h"

namespace {

const char *Usage = R"(Build Log: what you built this week, and what's left hanging, across every git repo.

Usage:
  buildlog                          open the window
  buildlog week [--weeks-ago N] [--json]
                                    the week's commits, projects and versions
  buildlog loose [--json]           uncommitted changes, unpushed commits,
                                    unmerged branches, stashes, repos with no remote
  buildlog --help | --version

Repos are found up to two folders deep under ~/Work, ~/Code, ~/Projects, ~/src
and ~/.config/omarchy/plugins. ~/.config/buildlog/config.json can set "roots",
"authors", "names", "skip" and "ignore_lines".
Exit status: 0 when the scan worked, 1 on a usage error or when git is missing.
)";

QTextStream &out() {
    static QTextStream stream(stdout);
    return stream;
}

QTextStream &err() {
    static QTextStream stream(stderr);
    return stream;
}

QString plural(int n, const QString &one, const QString &many) {
    return QString::number(n) + ' ' + (n == 1 ? one : many);
}

QString signedLines(int adds, int dels) {
    return QString("+%1 -%2").arg(adds).arg(dels);
}

bool reportProblem(const QString &problem) {
    if (problem == "git-missing") {
        err() << "buildlog: git isn't installed (omarchy-pkg-add git)\n";
        return true;
    }
    if (problem == "bad-config")
        err() << "buildlog: " << ScanSettings::defaultConfigFile() << " isn't a JSON object; using the defaults\n";
    return false;
}

} // namespace

bool Cli::handles(const QStringList &arguments) {
    // Every argument but "open" is a command, or an error answered without a
    // window: week, loose, --help, --version.
    return arguments.size() >= 2 && arguments[1] != "open";
}

int Cli::run(const QStringList &arguments, const QString &configFile) {
    const QString command = arguments.value(1);
    const QStringList options = arguments.mid(2);
    if (command == "--version" || command == "-v") {
        out() << "buildlog " << QCoreApplication::applicationVersion() << '\n';
        return 0;
    }
    if (command == "help" || command == "--help" || command == "-h") {
        out() << Usage;
        return 0;
    }
    if (command != "week" && command != "loose") {
        err() << "buildlog: unknown command \"" << command << "\"\n\n" << Usage;
        return 1;
    }

    bool json = false;
    int weeksAgo = 0;
    for (qsizetype i = 0; i < options.size(); ++i) {
        if (options[i] == "--json") {
            json = true;
        } else if (command == "week" && options[i] == "--weeks-ago" && i + 1 < options.size()) {
            bool ok = false;
            weeksAgo = options[++i].toInt(&ok);
            if (!ok || weeksAgo < 0) {
                err() << "buildlog: --weeks-ago takes a number of weeks, 0 or more\n";
                return 1;
            }
        } else {
            err() << "buildlog: unknown option \"" << options[i] << "\"\n\n" << Usage;
            return 1;
        }
    }

    QString configProblem;
    const ScanSettings settings = ScanSettings::load(configFile, &configProblem);
    const QDateTime start = Scanner::weekStart(QDate::currentDate(), -weeksAgo);
    const ScanResult result = Scanner::scanAll(settings, start, start.addDays(7));
    if (reportProblem(result.problem.isEmpty() ? configProblem : result.problem))
        return 1;

    if (command == "week") {
        const QVariantMap week = Scanner::week(result, start);
        if (json) {
            out() << QJsonDocument(QJsonObject::fromVariantMap(week)).toJson();
            return 0;
        }
        const QDate last = start.date().addDays(6);
        out() << start.date().toString("ddd MMM d") << " - " << last.toString("ddd MMM d") << ": "
              << plural(week["commits"].toInt(), "commit", "commits") << " in "
              << plural(week["projectCount"].toInt(), "project", "projects") << ", "
              << signedLines(week["adds"].toInt(), week["dels"].toInt()) << " lines, "
              << plural(week["versions"].toInt(), "version", "versions") << " shipped ("
              << week["previous"].toInt() << " commits the week before)\n";
        for (const QVariant &value : week["projects"].toList()) {
            const QVariantMap project = value.toMap();
            QStringList versions;
            for (const QVariant &version : project["versions"].toList())
                versions << version.toMap()["version"].toString();
            out() << "  " << project["name"].toString().leftJustified(28) << ' '
                  << plural(project["commits"].toInt(), "commit", "commits").leftJustified(12) << ' '
                  << signedLines(project["adds"].toInt(), project["dels"].toInt()).leftJustified(14)
                  << (versions.isEmpty() ? QString() : " shipped " + versions.join(", ")) << '\n';
        }
        return 0;
    }

    const QVariantList loose = Scanner::looseEnds(result);
    if (json) {
        out() << QJsonDocument(QJsonObject{{"repoCount", int(result.repos.size())},
                                           {"looseEnds", QJsonValue::fromVariant(loose)}})
                     .toJson();
        return 0;
    }
    out() << loose.size() << " of " << plural(int(result.repos.size()), "repo", "repos") << " "
          << (loose.size() == 1 ? "has" : "have") << " loose ends\n";
    for (const QVariant &value : loose) {
        const QVariantMap repo = value.toMap();
        QStringList parts;
        if (repo["noCommits"].toBool())
            parts << "nothing committed";
        else if (repo["noRemote"].toBool())
            parts << "no remote";
        if (const int n = repo["changed"].toInt())
            parts << QString::number(n) + " not committed";
        if (const int n = repo["unpushed"].toInt())
            parts << QString::number(n) + " not pushed";
        if (const int n = repo["branches"].toInt())
            parts << plural(n, "branch", "branches") + " not merged";
        if (const int n = repo["worktreeChanges"].toInt())
            parts << QString::number(n) + " changed in other worktrees";
        if (const int n = repo["stashes"].toInt())
            parts << QString::number(n) + " stashed";
        const QString branch = repo["branch"].toString();
        out() << repo["name"].toString() << "  " << repo["displayPath"].toString()
              << (branch.isEmpty() ? QString() : "  on " + branch) << "\n  " << parts.join(", ") << '\n';
    }
    return 0;
}
