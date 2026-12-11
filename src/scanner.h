#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>

// What to scan and whose commits count. Every field has a default; the
// optional ~/.config/buildlog/config.json overrides any of them:
//   {"roots": ["~/Work"], "authors": ["auxxed"], "names": {"auxxed.lights": "Lights"},
//    "skip": ["node_modules"], "ignore_lines": ["*.lock"]}
struct ScanSettings {
    QStringList roots;
    // Matched case-insensitively against "name <email>". Empty means every
    // git identity configured on this machine (global and per repo), and
    // everyone when there is none.
    QStringList authors;
    QHash<QString, QString> names;
    QStringList skip;
    QStringList ignoreLines;

    static ScanSettings defaults();
    // Defaults, overridden by the file when it exists. A file that isn't a
    // JSON object is reported through *problem and otherwise ignored.
    static ScanSettings load(const QString &configFile, QString *problem = nullptr);
    static QString defaultConfigFile();
};

struct Commit {
    QString sha;
    QDateTime when;
    QString subject;
    int adds = 0;
    int dels = 0;
    int files = 0;
    bool pushed = false;
};

struct Version {
    QString version;
    QDateTime when;
    QString subject;
};

// A local branch other than the checked-out one that holds work nowhere else:
// commits the current branch doesn't have, or commits no remote has.
struct BranchEnd {
    QString name;
    int unmerged = 0;
    int unpushed = 0;
    bool tracked = false;
};

struct WorktreeEnd {
    QString path;
    QString branch;
    int changed = 0;
};

struct FileChange {
    QString code;  // modified, added, deleted, renamed, untracked, conflict
    QString path;
};

struct RepoReport {
    QString path;
    QString name;
    QString url;
    QString branch;  // empty when detached
    bool mine = true;

    // The week.
    QList<Commit> commits;  // oldest first
    int previousCommits = 0;
    QList<Version> versions;

    // Loose ends.
    bool noCommits = false;
    bool noRemote = false;
    int totalCommits = 0;
    QList<FileChange> changes;
    QList<Commit> unpushed;  // on the current branch, newest first
    int unpushedTotal = 0;
    QList<BranchEnd> branches;
    QList<WorktreeEnd> worktrees;
    int stashes = 0;

    bool hasLooseEnds() const;
    int looseScore() const;
};

struct ScanResult {
    QList<RepoReport> repos;
    QStringList roots;
    QString problem;  // "git-missing", "bad-config", or empty
};

namespace Scanner {

// Monday 00:00 of the week `offset` weeks from the one holding `today`.
QDateTime weekStart(const QDate &today, int offset);

QString git(const QString &repo, const QStringList &args, bool *ok = nullptr,
            const std::atomic_bool *cancel = nullptr);
bool gitAvailable();
// A path under the home folder written from ~, the way people read it.
QString tilde(const QString &path);

// Git repositories up to two folders under each root, one per repository:
// symlinked copies and worktrees share a git directory and count once.
QStringList findRepos(const ScanSettings &settings, const std::atomic_bool *cancel = nullptr);
QString projectName(const QString &path, const ScanSettings &settings);
QString webUrl(const QString &remote);

RepoReport scanRepo(const QString &path, const ScanSettings &settings, const QDateTime &start,
                    const QDateTime &end, const std::atomic_bool *cancel = nullptr);
// Every repo, several at a time. Blocks until done; run it off the GUI thread.
ScanResult scanAll(const ScanSettings &settings, const QDateTime &start, const QDateTime &end,
                   const std::atomic_bool *cancel = nullptr);

// What the window and the command line show, as plain maps and lists.
QVariantMap week(const ScanResult &result, const QDateTime &start);
QVariantList looseEnds(const ScanResult &result);

} // namespace Scanner
