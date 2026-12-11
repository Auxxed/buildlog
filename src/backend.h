#pragma once

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QVariantList>
#include <QVariantMap>
#include <atomic>

#include "scanner.h"

// The window's state: one scan of every repo gives both the week and the
// loose ends. Scans run on a worker thread, and a result that arrives after
// the week was changed again is dropped.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY resultsChanged)
    Q_PROPERTY(int weekOffset READ weekOffset NOTIFY weekChanged)
    Q_PROPERTY(QDateTime weekStart READ weekStart NOTIFY weekChanged)
    Q_PROPERTY(QVariantMap week READ week NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList looseEnds READ looseEnds NOTIFY resultsChanged)
    Q_PROPERTY(QStringList roots READ roots NOTIFY resultsChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY resultsChanged)
    Q_PROPERTY(QDateTime scannedAt READ scannedAt NOTIFY resultsChanged)
    Q_PROPERTY(QString configFile READ configFile CONSTANT)

public:
    explicit Backend(const QString &configFile = ScanSettings::defaultConfigFile(), QObject *parent = nullptr);
    ~Backend() override;

    bool scanning() const { return m_scanning; }
    bool ready() const { return m_ready; }
    int weekOffset() const { return m_weekOffset; }
    QDateTime weekStart() const { return m_weekStart; }
    QVariantMap week() const { return m_week; }
    QVariantList looseEnds() const { return m_looseEnds; }
    QStringList roots() const { return m_roots; }
    QString problem() const { return m_problem; }
    QDateTime scannedAt() const { return m_scannedAt; }
    QString configFile() const { return Scanner::tilde(m_configFile); }

    Q_INVOKABLE void refresh();
    // Called when the window comes to the front: scans again only when the
    // last scan is older than a minute, or the week has turned over since.
    Q_INVOKABLE void refreshIfStale();
    Q_INVOKABLE void previousWeek();
    Q_INVOKABLE void nextWeek();
    Q_INVOKABLE void thisWeek();
    Q_INVOKABLE bool openTerminal(const QString &path);
    Q_INVOKABLE bool openWeb(const QString &url);

signals:
    void scanningChanged();
    void resultsChanged();
    void weekChanged();
    // Something the window says for a moment: "no-terminal", "no-browser".
    void notice(const QString &code);

private:
    void setWeekOffset(int offset);
    void finish(int generation, const QVariantMap &week, const QVariantList &looseEnds, const QStringList &roots,
                const QString &problem);

    QString m_configFile;
    bool m_scanning = false;
    bool m_ready = false;
    int m_weekOffset = 0;
    QDateTime m_weekStart;
    QVariantMap m_week;
    QVariantList m_looseEnds;
    QStringList m_roots;
    QString m_problem;
    QDateTime m_scannedAt;
    int m_generation = 0;
    bool m_again = false;
    std::atomic_bool m_cancel{false};
    QThreadPool m_pool;
};
