#include "project_scanner.h"
#include "env_utils.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

QString ProjectScanner::shortenHome(const QString& absPath) {
    const QString home = QDir::homePath();
    if (absPath.startsWith(home + QLatin1Char('/'))) {
        return QLatin1Char('~') + absPath.mid(home.size());
    }
    return absPath;
}

static QString findExec(const QStringList& candidates) {
    for (const QString& c : candidates) {
        if (c.startsWith('/')) {
            if (QFileInfo::exists(c) && QFileInfo(c).isExecutable()) return c;
        } else {
            const QString found = QStandardPaths::findExecutable(c);
            if (!found.isEmpty()) return found;
        }
    }
    return {};
}

QList<EditorTarget> ProjectScanner::availableEditors() {
    QList<EditorTarget> list;
    if (const QString bin = findExec({QStringLiteral("code"), QStringLiteral("code-oss"), QStringLiteral("codium")}); !bin.isEmpty()) {
        list.append({QStringLiteral("code"), QStringLiteral("Code - OSS"), bin, QStringLiteral("theme:com.visualstudio.code.oss")});
    }
    if (const QString bin = findExec({QStringLiteral("cursor"), QStringLiteral("/usr/share/cursor/cursor")}); !bin.isEmpty()) {
        list.append({QStringLiteral("cursor"), QStringLiteral("Cursor"), bin, QStringLiteral("theme:co.anysphere.cursor")});
    }
    if (const QString bin = findExec({QStringLiteral("antigravity-ide"), QStringLiteral("/opt/antigravity-ide/bin/antigravity-ide")}); !bin.isEmpty()) {
        list.append({QStringLiteral("antigravity"), QStringLiteral("Antigravity IDE"), bin, QStringLiteral("theme:antigravity-ide")});
    }
    return list;
}

bool ProjectScanner::openInEditor(const QString& projectPath, const EditorTarget& editor) {
    return EnvUtils::launchDetached(editor.binary, {projectPath});
}

bool ProjectScanner::openInTerminal(const QString& projectPath) {
    const QFileInfo fi(projectPath);
    const QString dir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    const QString term = findExec({QStringLiteral("xfce4-terminal"), QStringLiteral("kitty"), QStringLiteral("alacritty"), QStringLiteral("gnome-terminal"), QStringLiteral("konsole"), QStringLiteral("xterm")});
    if (term.isEmpty()) return false;
    return EnvUtils::launchDetached(term, {}, dir);
}

bool ProjectScanner::revealInFileManager(const QString& projectPath) {
    const QFileInfo fi(projectPath);
    const QString dir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    return EnvUtils::launchDetached(QStringLiteral("xdg-open"), {dir});
}

void ProjectScanner::refresh(const QStringList& searchPaths) {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QString key = searchPaths.join('|');
    if (now - lastScanMs_ < 30000 && key == lastKey_ && !projects_.isEmpty()) {
        return;
    }

    projects_.clear();
    QSet<QString> seen;

    auto addItem = [&](const QString& rawPath, const QString& kind) {
        const QFileInfo fi(rawPath);
        if (!fi.exists()) return;
        const QString abs = fi.absoluteFilePath();
        if (seen.contains(abs)) return;
        seen.insert(abs);
        ProjectItem item;
        item.path = abs;
        item.shortPath = shortenHome(abs);
        item.kind = kind;
        item.name = (kind == QStringLiteral("Workspace")) ? fi.completeBaseName() : fi.fileName();
        projects_.append(item);
    };

    const QString home = QDir::homePath();
    for (const QString& rawDir : searchPaths) {
        QString expanded = rawDir;
        if (expanded.startsWith(QStringLiteral("~/"))) {
            expanded = home + expanded.mid(1);
        } else if (expanded == QStringLiteral("~")) {
            expanded = home;
        }
        const QDir rootDir(expanded);
        if (!rootDir.exists()) continue;

        // Scan up to depth 3 cleanly, skipping heavy build/vendor dirs
        auto walkDir = [&](auto& self, const QDir& cur, int depth) -> void {
            if (QFileInfo::exists(cur.absoluteFilePath(QStringLiteral(".git")))) {
                addItem(cur.absolutePath(), QStringLiteral("Repo"));
                return;
            }
            const QFileInfoList wsFiles = cur.entryInfoList({QStringLiteral("*.code-workspace")}, QDir::Files | QDir::Readable);
            for (const QFileInfo& ws : wsFiles) {
                addItem(ws.absoluteFilePath(), QStringLiteral("Workspace"));
            }
            if (depth >= 3) return;
            const QFileInfoList subDirs = cur.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo& sub : subDirs) {
                const QString n = sub.fileName();
                if (n.startsWith('.') || n == QStringLiteral("node_modules") || n == QStringLiteral("dist") ||
                    n == QStringLiteral("build") || n == QStringLiteral("__pycache__") || n == QStringLiteral("venv")) {
                    continue;
                }
                self(self, QDir(sub.absoluteFilePath()), depth + 1);
            }
        };
        walkDir(walkDir, rootDir, 0);
    }

    // Read recent VS Code / Cursor / Antigravity workspaces
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    const QStringList storagePaths = {
        configHome + QStringLiteral("/Code/User/globalStorage/storage.json"),
        configHome + QStringLiteral("/Code - OSS/User/globalStorage/storage.json"),
        configHome + QStringLiteral("/Cursor/User/globalStorage/storage.json"),
        configHome + QStringLiteral("/Antigravity IDE/User/globalStorage/storage.json"),
    };
    for (const QString& sp : storagePaths) {
        QFile f(sp);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        const QJsonObject wsObj = doc.object()
            .value(QStringLiteral("profileAssociations")).toObject()
            .value(QStringLiteral("workspaces")).toObject();
        for (auto it = wsObj.begin(); it != wsObj.end(); ++it) {
            const QString uri = it.key();
            if (uri.startsWith(QStringLiteral("file://"))) {
                const QString decoded = QUrl(uri).toLocalFile();
                if (decoded == home) continue;
                const QString kind = decoded.endsWith(QStringLiteral(".code-workspace"))
                    ? QStringLiteral("Workspace")
                    : QStringLiteral("Recent");
                addItem(decoded, kind);
            }
        }
    }

    std::sort(projects_.begin(), projects_.end(), [](const ProjectItem& a, const ProjectItem& b) {
        auto rank = [](const QString& k) {
            if (k == QStringLiteral("Workspace")) return 0;
            if (k == QStringLiteral("Repo")) return 1;
            return 2;
        };
        if (rank(a.kind) != rank(b.kind)) return rank(a.kind) < rank(b.kind);
        return a.name.toLower() < b.name.toLower();
    });

    lastScanMs_ = now;
    lastKey_ = key;
}
