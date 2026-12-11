#include "scanner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <algorithm>

namespace {

// Field and record separators in git's --format output, so a subject with
// tabs or newlines can't split a record.
const QChar Field(0x1f), Record(0x1e);

QString expandHome(const QString &path) {
    if (path == "~")
        return QDir::homePath();
    if (path.startsWith("~/"))
        return QDir::homePath() + path.mid(1);
    return path;
}

} // namespace

QString Scanner::tilde(const QString &path) {
    const QString home = QDir::homePath();
    if (path == home)
        return "~";
    if (path.startsWith(home + '/'))
        return "~" + path.mid(home.size());
    return path;
}

namespace {

QString canonical(const QString &path) {
    const QString resolved = QFileInfo(path).canonicalFilePath();
    return resolved.isEmpty() ? QDir::cleanPath(path) : resolved;
}

// Git takes "YYYY-MM-DD HH:MM:SS +ZZZZ" in every version, unlike ISO 8601
// with a Z, so the window's ends are written that way, in UTC.
QString gitDate(const QDateTime &when) {
    return when.toUTC().toString("yyyy-MM-dd HH:mm:ss") + " +0000";
}

QDateTime parseDate(const QString &iso) {
    return QDateTime::fromString(iso.trimmed(), Qt::ISODate).toLocalTime();
}

QStringList subfolders(const QString &dir, const QStringList &skip) {
    QStringList found;
    const QFileInfoList entries = QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &entry : entries)
        if (!entry.fileName().startsWith('.') && !skip.contains(entry.fileName()))
            found << entry.filePath();
    return found;
}

bool exists(const QString &path) { return QFileInfo::exists(path); }

// A rename in --numstat reads "src/{old => new}/file" or "old => new".
QString renamedPath(const QString &path) {
    if (!path.contains(" => "))
        return path;
    static const QRegularExpression braces(R"(^(.*)\{(.*) => (.*)\}(.*)$)");
    if (const auto match = braces.match(path); match.hasMatch())
        return QString(match.captured(1) + match.captured(3) + match.captured(4)).replace("//", "/");
    return path.section(" => ", -1);
}

QList<QRegularExpression> globs(const QStringList &patterns) {
    QList<QRegularExpression> list;
    for (const QString &pattern : patterns)
        list << QRegularExpression(
            QRegularExpression::wildcardToRegularExpression(pattern, QRegularExpression::NonPathWildcardConversion));
    return list;
}

bool matchesAny(const QString &path, const QList<QRegularExpression> &patterns) {
    return std::any_of(patterns.begin(), patterns.end(),
                       [&](const QRegularExpression &rx) { return rx.match(path).hasMatch(); });
}

bool isAuthor(const QString &author, const QStringList &authors) {
    if (authors.isEmpty())
        return true;
    return std::any_of(authors.begin(), authors.end(),
                       [&](const QString &a) { return author.contains(a, Qt::CaseInsensitive); });
}

QString versionIn(const QString &subject) {
    static const QList<QRegularExpression> patterns{
        QRegularExpression(R"(\((v?\d+\.\d+(?:\.\d+)?)\)\s*$)"),
        QRegularExpression(R"(^(?:Release|Bump(?: to)?|Version)\s+v?(\d+\.\d+(?:\.\d+)?)\b)",
                           QRegularExpression::CaseInsensitiveOption),
        QRegularExpression(R"(^v(\d+\.\d+(?:\.\d+)?)\b)"),
    };
    for (const QRegularExpression &rx : patterns)
        if (const auto match = rx.match(subject); match.hasMatch())
            return match.captured(1).startsWith('v') ? match.captured(1).mid(1) : match.captured(1);
    return {};
}

QList<int> versionParts(const QString &version) {
    QList<int> parts;
    for (const QString &part : version.split('.'))
        parts << part.toInt();
    return parts;
}

QString changeCode(const QString &xy) {
    if (xy == "??")
        return "untracked";
    if (xy.contains('U') || xy == "AA" || xy == "DD")
        return "conflict";
    if (xy.contains('R') || xy.contains('C'))
        return "renamed";
    if (xy.contains('D'))
        return "deleted";
    if (xy.startsWith('A'))
        return "added";
    return "modified";
}

QList<FileChange> parseStatus(const QString &porcelain) {
    QList<FileChange> changes;
    for (const QString &line : porcelain.split('\n', Qt::SkipEmptyParts))
        if (line.size() > 3)
            changes << FileChange{changeCode(line.left(2)), line.mid(3)};
    return changes;
}

const int MaxListed = 100;

} // namespace

// --- settings ----------------------------------------------------------------

ScanSettings ScanSettings::defaults() {
    ScanSettings settings;
    // The usual homes for projects, plus Omarchy's plugin folder. Roots that
    // don't exist are skipped.
    settings.roots = {"~/Work", "~/Code", "~/Projects", "~/src", "~/.config/omarchy/plugins"};
    settings.skip = {"node_modules", "third_party", "vendor"};
    settings.ignoreLines = {"*.lock", "*-lock.json", "*.min.js", "*.min.css", "*.map", "*.svg",
                            "*/vendor/*", "vendor/*", "dist/*", "*/dist/*"};
    return settings;
}

QString ScanSettings::defaultConfigFile() {
    QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (config.isEmpty())
        config = QDir::homePath() + "/.config";
    return config + "/buildlog/config.json";
}

ScanSettings ScanSettings::load(const QString &configFile, QString *problem) {
    ScanSettings settings = defaults();
    QFile file(configFile);
    if (!file.open(QIODevice::ReadOnly))
        return settings;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        if (problem)
            *problem = "bad-config";
        return settings;
    }
    const QJsonObject object = document.object();
    auto strings = [&](const char *key, QStringList *into) {
        if (object.value(key).isArray()) {
            into->clear();
            for (const QJsonValue &value : object.value(key).toArray())
                if (value.isString() && !value.toString().isEmpty())
                    *into << value.toString();
        }
    };
    strings("roots", &settings.roots);
    strings("authors", &settings.authors);
    strings("skip", &settings.skip);
    strings("ignore_lines", &settings.ignoreLines);
    const QJsonObject names = object.value("names").toObject();
    for (auto it = names.begin(); it != names.end(); ++it)
        if (it.value().isString())
            settings.names.insert(expandHome(it.key()), it.value().toString());
    return settings;
}

// --- git ---------------------------------------------------------------------

bool Scanner::gitAvailable() { return !QStandardPaths::findExecutable("git").isEmpty(); }

QString Scanner::git(const QString &repo, const QStringList &args, bool *ok, const std::atomic_bool *cancel) {
    if (ok)
        *ok = false;
    if (cancel && cancel->load())
        return {};
    static const QProcessEnvironment environment = [] {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        // Reading must never take the index lock from under a git command
        // the user is running, nor ask for a password.
        env.insert("GIT_OPTIONAL_LOCKS", "0");
        env.insert("GIT_TERMINAL_PROMPT", "0");
        env.insert("LC_ALL", "C");
        return env;
    }();
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setProgram("git");
    process.setArguments(QStringList{"-C", repo, "-c", "core.quotepath=off", "-c", "color.ui=never"} + args);
    process.setStandardInputFile(QProcess::nullDevice());
    process.start();
    if (!process.waitForStarted(5000))
        return {};
    if (!process.waitForFinished(30000)) {
        process.kill();
        process.waitForFinished(1000);
        return {};
    }
    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    if (ok)
        *ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 ? output : QString();
}

QDateTime Scanner::weekStart(const QDate &today, int offset) {
    const QDate monday = today.addDays(1 - today.dayOfWeek() + 7 * offset);
    return QDateTime(monday, QTime(0, 0));
}

// --- discovery ---------------------------------------------------------------

QStringList Scanner::findRepos(const ScanSettings &settings, const std::atomic_bool *cancel) {
    QStringList repos;
    QSet<QString> seen;
    for (const QString &root : settings.roots) {
        const QString dir = expandHome(root);
        if (!QFileInfo(dir).isDir())
            continue;
        const QStringList level1 = subfolders(dir, settings.skip);
        QStringList candidates{dir};
        candidates << level1;
        for (const QString &folder : level1)
            if (!exists(folder + "/.git"))
                candidates << subfolders(folder, settings.skip);
        for (const QString &candidate : candidates) {
            if (!exists(candidate + "/.git"))
                continue;
            bool ok = false;
            const QString common =
                git(candidate, {"rev-parse", "--path-format=absolute", "--git-common-dir"}, &ok, cancel).trimmed();
            const QString key = ok && !common.isEmpty() ? canonical(common) : canonical(candidate);
            if (!seen.contains(key)) {
                seen.insert(key);
                repos << canonical(candidate);
            }
        }
    }
    return repos;
}

QString Scanner::projectName(const QString &path, const ScanSettings &settings) {
    const QString folder = QFileInfo(path).fileName();
    if (settings.names.contains(path))
        return settings.names.value(path);
    if (settings.names.contains(folder))
        return settings.names.value(folder);
    // An Omarchy plugin names itself in its manifest.
    QFile manifest(path + "/manifest.json");
    if (manifest.open(QIODevice::ReadOnly)) {
        const QString name = QJsonDocument::fromJson(manifest.readAll()).object().value("name").toString().trimmed();
        if (!name.isEmpty())
            return name;
    }
    for (const char *readme : {"README.md", "readme.md", "README"}) {
        QFile file(path + '/' + readme);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        for (int i = 0; i < 15 && !file.atEnd(); ++i) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (!line.startsWith("# "))
                continue;
            static const QRegularExpression markup(R"([*_`\[\]]|\(.*?\))");
            const QString title = line.mid(2).remove(markup).trimmed();
            if (!title.isEmpty() && title.size() <= 40)
                return title;
        }
        break;
    }
    QStringList words = folder.split(QRegularExpression("[-_.]+"), Qt::SkipEmptyParts);
    for (QString &word : words)
        word[0] = word[0].toUpper();
    return words.isEmpty() ? folder : words.join(' ');
}

QString Scanner::webUrl(const QString &remote) {
    static const QRegularExpression ssh(R"(^(?:git@|ssh://git@)([^:/]+)[:/](.+?)(?:\.git)?/?$)");
    static const QRegularExpression https(R"(^https?://(?:[^@/]+@)?([^/]+)/(.+?)(?:\.git)?/?$)");
    if (const auto match = ssh.match(remote.trimmed()); match.hasMatch())
        return "https://" + match.captured(1) + '/' + match.captured(2);
    if (const auto match = https.match(remote.trimmed()); match.hasMatch())
        return "https://" + match.captured(1) + '/' + match.captured(2);
    return {};
}

// --- one repo ----------------------------------------------------------------

bool RepoReport::hasLooseEnds() const { return looseScore() > 0; }

int RepoReport::looseScore() const {
    if (!mine)
        return 0;
    int score = int(changes.size()) + unpushedTotal + int(branches.size()) + stashes;
    for (const WorktreeEnd &worktree : worktrees)
        score += worktree.changed;
    if (noCommits || (noRemote && totalCommits > 0))
        score += 1;
    return score;
}

RepoReport Scanner::scanRepo(const QString &path, const ScanSettings &settings, const QDateTime &start,
                             const QDateTime &end, const std::atomic_bool *cancel) {
    RepoReport report;
    report.path = path;
    report.name = projectName(path, settings);

    bool hasHead = false;
    git(path, {"rev-parse", "--verify", "-q", "HEAD"}, &hasHead, cancel);
    report.noCommits = !hasHead;
    const QStringList remotes = git(path, {"remote"}, nullptr, cancel).split('\n', Qt::SkipEmptyParts);
    report.noRemote = remotes.isEmpty();
    if (!report.noRemote) {
        const QString remote = remotes.contains("origin") ? QString("origin") : remotes.first();
        report.url = webUrl(git(path, {"remote", "get-url", remote}, nullptr, cancel));
    }
    report.branch = git(path, {"branch", "--show-current"}, nullptr, cancel).trimmed();

    // Whose commits count. scanAll fills in the identities configured on
    // this machine when the settings name no one; with none anywhere, every
    // commit counts.
    const QStringList &authors = settings.authors;
    if (hasHead && !authors.isEmpty()) {
        QStringList args{"log", "--branches", "--remotes", "-1", "--format=%H", "--regexp-ignore-case",
                         "--fixed-strings"};
        for (const QString &author : authors)
            args << "--author=" + author;
        report.mine = !git(path, args, nullptr, cancel).trimmed().isEmpty();
    }
    if (!report.mine)
        return report;  // someone else's project, cloned here

    // The week, and the one before it for comparison.
    if (hasHead) {
        const QDateTime previousStart = start.addDays(-start.daysTo(end));
        const QString log = git(path,
                                {"log", "--branches", "--remotes", "--tags", "--no-merges",
                                 "--since=" + gitDate(previousStart), "--until=" + gitDate(end),
                                 QString("--format=%1%H%2%an%2%ae%2%aI%2%s").arg(Record).arg(Field), "--numstat"},
                                nullptr, cancel);
        const QSet<QString> pushed = [&] {
            const QStringList shas =
                git(path, {"rev-list", "--remotes", "--since=" + gitDate(start)}, nullptr, cancel)
                    .split('\n', Qt::SkipEmptyParts);
            return QSet<QString>(shas.begin(), shas.end());
        }();
        const QList<QRegularExpression> ignored = globs(settings.ignoreLines);
        QSet<QString> seen;
        for (const QString &record : log.split(Record, Qt::SkipEmptyParts)) {
            const QStringList lines = record.split('\n');
            const QStringList head = lines.first().split(Field);
            if (head.size() < 5 || seen.contains(head[0]))
                continue;
            seen.insert(head[0]);
            if (!isAuthor(head[1] + " <" + head[2] + ">", authors))
                continue;
            const QDateTime when = parseDate(head[3]);
            if (when >= previousStart && when < start) {
                ++report.previousCommits;
                continue;
            }
            if (when < start || when >= end)
                continue;
            Commit commit{head[0], when, head[4].trimmed()};
            commit.pushed = pushed.contains(commit.sha);
            for (const QString &line : lines.mid(1)) {
                const QStringList parts = line.split('\t');
                if (parts.size() != 3)
                    continue;
                ++commit.files;
                if (parts[0] == "-" || matchesAny(renamedPath(parts[2]), ignored))
                    continue;
                commit.adds += parts[0].toInt();
                commit.dels += parts[1].toInt();
            }
            report.commits << commit;
        }
        std::sort(report.commits.begin(), report.commits.end(),
                  [](const Commit &a, const Commit &b) { return a.when < b.when; });

        QMap<QString, Version> versions;
        for (const Commit &commit : report.commits)
            if (const QString version = versionIn(commit.subject); !version.isEmpty() && !versions.contains(version))
                versions.insert(version, Version{version, commit.when, commit.subject});
        const QString tags = git(path, {"for-each-ref", "refs/tags",
                                        QString("--format=%(refname:short)%1%(creatordate:iso-strict)").arg(Field)},
                                 nullptr, cancel);
        static const QRegularExpression tagVersion(R"(^v?(\d+\.\d+(?:\.\d+)?)$)");
        for (const QString &line : tags.split('\n', Qt::SkipEmptyParts)) {
            const QString name = line.section(Field, 0, 0);
            const QDateTime when = parseDate(line.section(Field, 1));
            const auto match = tagVersion.match(name);
            if (match.hasMatch() && when.isValid() && when >= start && when < end && !versions.contains(match.captured(1)))
                versions.insert(match.captured(1), Version{match.captured(1), when, "Tagged " + name});
        }
        report.versions = versions.values();
        std::sort(report.versions.begin(), report.versions.end(), [](const Version &a, const Version &b) {
            return a.when != b.when ? a.when < b.when : versionParts(a.version) < versionParts(b.version);
        });
    }

    // Loose ends: work that exists only in this folder.
    report.changes = parseStatus(git(path, {"status", "--porcelain"}, nullptr, cancel));
    if (hasHead) {
        report.totalCommits = git(path, {"rev-list", "--count", "HEAD"}, nullptr, cancel).trimmed().toInt();
        if (!report.noRemote) {
            report.unpushedTotal =
                git(path, {"rev-list", "--count", "HEAD", "--not", "--remotes"}, nullptr, cancel).trimmed().toInt();
            const QString unpushed =
                git(path,
                    {"log", "-n", QString::number(MaxListed),
                     QString("--format=%1%H%2%aI%2%s").arg(Record).arg(Field), "HEAD", "--not", "--remotes"},
                    nullptr, cancel);
            for (const QString &record : unpushed.split(Record, Qt::SkipEmptyParts)) {
                const QStringList head = record.trimmed().split(Field);
                if (head.size() >= 3)
                    report.unpushed << Commit{head[0], parseDate(head[1]), head[2]};
            }
        }
        report.stashes = int(git(path, {"stash", "list"}, nullptr, cancel).split('\n', Qt::SkipEmptyParts).size());

        const QString heads = git(
            path, {"for-each-ref", "refs/heads", QString("--format=%(refname:short)%1%(upstream:short)").arg(Field)},
            nullptr, cancel);
        for (const QString &line : heads.split('\n', Qt::SkipEmptyParts)) {
            if (report.branches.size() >= MaxListed)
                break;
            BranchEnd branch;
            branch.name = line.section(Field, 0, 0);
            branch.tracked = !line.section(Field, 1).isEmpty();
            if (branch.name == report.branch)
                continue;
            const QString ref = "refs/heads/" + branch.name;
            branch.unmerged = git(path, {"rev-list", "--count", "HEAD.." + ref}, nullptr, cancel).trimmed().toInt();
            // A branch the current one already holds is no loose end: its
            // commits are counted, pushed or not, with the current branch's.
            if (branch.unmerged == 0)
                continue;
            if (!report.noRemote)
                branch.unpushed =
                    git(path, {"rev-list", "--count", ref, "--not", "--remotes"}, nullptr, cancel).trimmed().toInt();
            report.branches << branch;
        }
    }

    // Other worktrees of this repo with changes in them.
    const QString self = canonical(path);
    QString worktreePath, worktreeBranch;
    bool bare = false;
    auto flush = [&] {
        if (!worktreePath.isEmpty() && !bare && canonical(worktreePath) != self && QFileInfo(worktreePath).isDir()) {
            const int changed = int(parseStatus(git(worktreePath, {"status", "--porcelain"}, nullptr, cancel)).size());
            if (changed > 0)
                report.worktrees << WorktreeEnd{worktreePath, worktreeBranch, changed};
        }
        worktreePath.clear();
        worktreeBranch.clear();
        bare = false;
    };
    const QString worktrees = git(path, {"worktree", "list", "--porcelain"}, nullptr, cancel);
    for (const QString &line : worktrees.split('\n')) {
        if (line.isEmpty())
            flush();
        else if (line.startsWith("worktree "))
            worktreePath = line.mid(9);
        else if (line.startsWith("branch refs/heads/"))
            worktreeBranch = line.mid(18);
        else if (line == "bare")
            bare = true;
    }
    flush();
    return report;
}

ScanResult Scanner::scanAll(const ScanSettings &settings, const QDateTime &start, const QDateTime &end,
                            const std::atomic_bool *cancel) {
    ScanResult result;
    for (const QString &root : settings.roots)
        if (QFileInfo(expandHome(root)).isDir())
            result.roots << tilde(canonical(expandHome(root)));
    if (!gitAvailable()) {
        result.problem = "git-missing";
        return result;
    }
    const QStringList repos = findRepos(settings, cancel);
    QThreadPool pool;
    pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount(), 2, 8));

    // Without authors in the settings, "you" is every git identity set up on
    // this machine: the global one and each repo's own. A plugin cloned from
    // someone else carries no identity, so its commits don't count, and its
    // folder isn't listed.
    ScanSettings effective = settings;
    if (effective.authors.isEmpty()) {
        QList<QStringList> identities(repos.size() + 1);
        for (qsizetype i = 0; i <= repos.size(); ++i)
            pool.start([&, i] {
                const QString where = i < repos.size() ? repos[i] : QDir::homePath();
                const QString scope = i < repos.size() ? "--local" : "--global";
                for (const char *key : {"user.name", "user.email"})
                    if (const QString value = git(where, {"config", scope, key}, nullptr, cancel).trimmed();
                        !value.isEmpty())
                        identities[i] << value;
            });
        pool.waitForDone();
        for (const QStringList &identity : identities)
            for (const QString &value : identity)
                if (!effective.authors.contains(value, Qt::CaseInsensitive))
                    effective.authors << value;
    }

    QList<RepoReport> reports(repos.size());
    for (qsizetype i = 0; i < repos.size(); ++i)
        pool.start([&, i] { reports[i] = scanRepo(repos[i], effective, start, end, cancel); });
    pool.waitForDone();
    for (const RepoReport &report : reports)
        if (report.mine)
            result.repos << report;
    return result;
}

// --- what the window shows -----------------------------------------------------

QVariantMap Scanner::week(const ScanResult &result, const QDateTime &start) {
    const QDate first = start.date();
    QList<int> dayCommits(7), dayAdds(7), dayDels(7);
    int commits = 0, adds = 0, dels = 0, pushed = 0, previous = 0, versions = 0;

    QList<const RepoReport *> active;
    for (const RepoReport &repo : result.repos) {
        previous += repo.previousCommits;
        versions += int(repo.versions.size());
        if (!repo.commits.isEmpty())
            active << &repo;
        for (const Commit &commit : repo.commits) {
            const qint64 day = first.daysTo(commit.when.date());
            if (day >= 0 && day < 7) {
                ++dayCommits[day];
                dayAdds[day] += commit.adds;
                dayDels[day] += commit.dels;
            }
            ++commits;
            adds += commit.adds;
            dels += commit.dels;
            pushed += commit.pushed;
        }
    }
    std::sort(active.begin(), active.end(), [](const RepoReport *a, const RepoReport *b) {
        return a->commits.size() != b->commits.size() ? a->commits.size() > b->commits.size()
                                                       : a->name.compare(b->name, Qt::CaseInsensitive) < 0;
    });

    QVariantList dayList;
    int activeDays = 0;
    for (int i = 0; i < 7; ++i) {
        activeDays += dayCommits[i] > 0;
        // A QDateTime at local midnight, not a QDate: QML turns a QDate into
        // midnight UTC, which is the day before west of Greenwich.
        dayList << QVariantMap{{"date", QDateTime(first.addDays(i), QTime(0, 0))},
                               {"commits", dayCommits[i]},
                               {"adds", dayAdds[i]},
                               {"dels", dayDels[i]}};
    }

    QVariantList projects;
    for (const RepoReport *repo : active) {
        QVariantList log, versionList;
        int projectAdds = 0, projectDels = 0;
        QSet<QDate> projectDays;
        for (auto it = repo->commits.crbegin(); it != repo->commits.crend(); ++it) {
            log << QVariantMap{{"sha", it->sha.left(7)}, {"subject", it->subject}, {"when", it->when},
                               {"adds", it->adds},       {"dels", it->dels},       {"pushed", it->pushed}};
            projectAdds += it->adds;
            projectDels += it->dels;
            projectDays.insert(it->when.date());
        }
        for (const Version &version : repo->versions)
            versionList << QVariantMap{{"version", version.version}, {"when", version.when}};
        projects << QVariantMap{{"name", repo->name},
                                {"path", repo->path},
                                {"displayPath", tilde(repo->path)},
                                {"url", repo->url},
                                {"branch", repo->branch},
                                {"remote", !repo->noRemote},
                                {"commits", int(repo->commits.size())},
                                {"adds", projectAdds},
                                {"dels", projectDels},
                                {"days", int(projectDays.size())},
                                {"versions", versionList},
                                {"log", log}};
    }

    return {{"start", start},
            {"commits", commits},
            {"adds", adds},
            {"dels", dels},
            {"pushed", pushed},
            {"previous", previous},
            {"versions", versions},
            {"activeDays", activeDays},
            {"projectCount", int(active.size())},
            {"repoCount", int(result.repos.size())},
            {"days", dayList},
            {"projects", projects}};
}

QVariantList Scanner::looseEnds(const ScanResult &result) {
    QList<const RepoReport *> loose;
    for (const RepoReport &repo : result.repos)
        if (repo.hasLooseEnds())
            loose << &repo;
    std::sort(loose.begin(), loose.end(), [](const RepoReport *a, const RepoReport *b) {
        return a->looseScore() != b->looseScore() ? a->looseScore() > b->looseScore()
                                                  : a->name.compare(b->name, Qt::CaseInsensitive) < 0;
    });

    QVariantList list;
    for (const RepoReport *repo : loose) {
        // The detail pane is one flat list: a section heading, then its rows.
        QVariantList rows;
        auto section = [&](const char *key, int count) {
            rows << QVariantMap{{"type", "section"}, {"key", key}, {"count", count}};
        };
        if (repo->noCommits)
            rows << QVariantMap{{"type", "note"}, {"key", "noCommits"}, {"count", 0}};
        else if (repo->noRemote)
            rows << QVariantMap{{"type", "note"}, {"key", "noRemote"}, {"count", repo->totalCommits}};
        if (!repo->changes.isEmpty()) {
            section("changes", int(repo->changes.size()));
            for (const FileChange &change : repo->changes.mid(0, MaxListed))
                rows << QVariantMap{{"type", "file"}, {"key", change.code}, {"text", change.path}};
            if (repo->changes.size() > MaxListed)
                rows << QVariantMap{{"type", "more"}, {"count", int(repo->changes.size() - MaxListed)}};
        }
        if (repo->unpushedTotal > 0) {
            section("unpushed", repo->unpushedTotal);
            for (const Commit &commit : repo->unpushed)
                rows << QVariantMap{{"type", "commit"}, {"text", commit.subject}, {"sha", commit.sha.left(7)},
                                    {"when", commit.when}};
            if (repo->unpushedTotal > repo->unpushed.size())
                rows << QVariantMap{{"type", "more"}, {"count", int(repo->unpushedTotal - repo->unpushed.size())}};
        }
        if (!repo->branches.isEmpty()) {
            section("branches", int(repo->branches.size()));
            for (const BranchEnd &branch : repo->branches)
                rows << QVariantMap{{"type", "branch"},
                                    {"text", branch.name},
                                    {"unmerged", branch.unmerged},
                                    {"unpushed", branch.unpushed},
                                    {"remote", !repo->noRemote}};
        }
        int worktreeChanges = 0;
        if (!repo->worktrees.isEmpty()) {
            section("worktrees", int(repo->worktrees.size()));
            for (const WorktreeEnd &worktree : repo->worktrees) {
                worktreeChanges += worktree.changed;
                rows << QVariantMap{{"type", "worktree"},
                                    {"text", tilde(worktree.path)},
                                    {"branch", worktree.branch},
                                    {"count", worktree.changed}};
            }
        }
        if (repo->stashes > 0)
            section("stashes", repo->stashes);

        list << QVariantMap{{"name", repo->name},
                            {"path", repo->path},
                            {"displayPath", tilde(repo->path)},
                            {"url", repo->url},
                            {"branch", repo->branch},
                            {"noRemote", repo->noRemote},
                            {"noCommits", repo->noCommits},
                            {"totalCommits", repo->totalCommits},
                            {"changed", int(repo->changes.size())},
                            {"unpushed", repo->unpushedTotal},
                            {"branches", int(repo->branches.size())},
                            {"worktreeChanges", worktreeChanges},
                            {"stashes", repo->stashes},
                            {"score", repo->looseScore()},
                            {"rows", rows}};
    }
    return list;
}
