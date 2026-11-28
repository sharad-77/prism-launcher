#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

struct DesktopApp {
    QString id;           // e.g. "cursor.desktop"
    QString name;
    QString genericName;
    QString comment;
    QString execRaw;
    QString iconId;       // "theme:..." or "file:..."
    QString desktopFile;
    QStringList keywords;
    bool terminal = false;
    int launchCount = 0;
    int defaultPriority = 1;
};

class DesktopAppScanner {
public:
    DesktopAppScanner();

    void refresh();
    const QList<DesktopApp>& apps() const { return apps_; }

    bool launch(const DesktopApp& app);
    void recordLaunch(const QString& appId);

    static QString cleanExecCommand(const QString& rawExec, QString& outProgram, QStringList& outArgs);

private:
    void loadUsageStats();
    void saveUsageStats() const;
    static QString usageStatsPath();

    QList<DesktopApp> apps_;
    QHash<QString, int> usage_;
};
