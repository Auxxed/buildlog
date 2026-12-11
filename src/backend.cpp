#include "backend.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

Backend::Backend(const QString &configFile, QObject *parent) : QObject(parent), m_configFile(configFile) {
    m_pool.setMaxThreadCount(1);
    m_weekStart = Scanner::weekStart(QDate::currentDate(), 0);
}

Backend::~Backend() {
    // Each git call checks the flag first, so a scan in progress ends after
    // the commands already running, instead of reading every repo.
    m_cancel = true;
    m_pool.waitForDone();
}

void Backend::refresh() {
    // One scan at a time; asking during one runs another right after it, so
    // the window ends on the latest state of the disk and the week.
    if (m_scanning) {
        m_again = true;
        return;
    }
    m_again = false;
    m_scanning = true;
    emit scanningChanged();

    const QDateTime start = Scanner::weekStart(QDate::currentDate(), m_weekOffset);
    if (start != m_weekStart) {
        m_weekStart = start;
        emit weekChanged();
    }
    const int generation = ++m_generation;
    const QString configFile = m_configFile;
    m_pool.start([this, generation, start, configFile] {
        QString configProblem;
        const ScanSettings settings = ScanSettings::load(configFile, &configProblem);
        const ScanResult result = Scanner::scanAll(settings, start, start.addDays(7), &m_cancel);
        const QVariantMap week = Scanner::week(result, start);
        const QVariantList looseEnds = Scanner::looseEnds(result);
        const QString problem = result.problem.isEmpty() ? configProblem : result.problem;
        QMetaObject::invokeMethod(
            this, [=, this] { finish(generation, week, looseEnds, result.roots, problem); }, Qt::QueuedConnection);
    });
}

void Backend::finish(int generation, const QVariantMap &week, const QVariantList &looseEnds,
                     const QStringList &roots, const QString &problem) {
    m_scanning = false;
    // A week picked while this scan ran asks for another; this one's result
    // still updates the loose ends, which don't depend on the week.
    const bool current = generation == m_generation && week.value("start").toDateTime() == m_weekStart;
    if (current)
        m_week = week;
    m_looseEnds = looseEnds;
    m_roots = roots;
    m_problem = problem;
    m_scannedAt = QDateTime::currentDateTime();
    m_ready = true;
    emit resultsChanged();
    emit scanningChanged();
    if (m_again || !current)
        refresh();
}

void Backend::refreshIfStale() {
    if (m_scanning)
        return;
    const bool weekTurned = Scanner::weekStart(QDate::currentDate(), m_weekOffset) != m_weekStart;
    if (!m_scannedAt.isValid() || weekTurned || m_scannedAt.secsTo(QDateTime::currentDateTime()) > 60)
        refresh();
}

void Backend::setWeekOffset(int offset) {
    offset = qMin(offset, 0);
    if (offset == m_weekOffset)
        return;
    m_weekOffset = offset;
    m_weekStart = Scanner::weekStart(QDate::currentDate(), m_weekOffset);
    emit weekChanged();
    refresh();
}

void Backend::previousWeek() { setWeekOffset(m_weekOffset - 1); }
void Backend::nextWeek() { setWeekOffset(m_weekOffset + 1); }
void Backend::thisWeek() { setWeekOffset(0); }

bool Backend::openTerminal(const QString &path) {
    if (path.isEmpty() || !QFileInfo(path).isDir())
        return false;
    // The user's default terminal, the way Omarchy's own launcher opens one,
    // as its own app under uwsm so it outlives this window.
    QString program = QStandardPaths::findExecutable("xdg-terminal-exec");
    if (program.isEmpty()) {
        emit notice("no-terminal");
        return false;
    }
    QStringList arguments{"--dir=" + path};
    if (const QString uwsm = QStandardPaths::findExecutable("uwsm-app"); !uwsm.isEmpty()) {
        arguments.prepend(program);
        arguments.prepend("--");
        program = uwsm;
    }
    if (!QProcess::startDetached(program, arguments, path)) {
        emit notice("no-terminal");
        return false;
    }
    return true;
}

bool Backend::openWeb(const QString &url) {
    const QUrl link(url);
    if (!link.isValid() || (link.scheme() != "https" && link.scheme() != "http"))
        return false;
    if (!QDesktopServices::openUrl(link)) {
        emit notice("no-browser");
        return false;
    }
    return true;
}
