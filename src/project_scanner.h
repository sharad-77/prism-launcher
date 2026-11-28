#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct ProjectItem {
    QString name;
    QString path;
    QString shortPath;
    QString kind;  // "Workspace", "Repo", "Recent"
};

struct EditorTarget {
    QString id;       // "code", "cursor", "antigravity", "terminal", "files"
    QString label;
    QString binary;
    QString iconId;
};

class ProjectScanner {
public:
    void refresh(const QStringList& searchPaths);
    const QList<ProjectItem>& projects() const { return projects_; }

    static QList<EditorTarget> availableEditors();
    static bool openInEditor(const QString& projectPath, const EditorTarget& editor);
    static bool openInTerminal(const QString& projectPath);
    static bool revealInFileManager(const QString& projectPath);
    static QString shortenHome(const QString& absPath);

private:
    QList<ProjectItem> projects_;
    qint64 lastScanMs_ = 0;
    QString lastKey_;
};
