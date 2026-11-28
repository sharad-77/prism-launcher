#include "desktop_apps.h"
#include "env_utils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <algorithm>

DesktopAppScanner::DesktopAppScanner() {
    loadUsageStats();
    refresh();
}

QString DesktopAppScanner::usageStatsPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/prism-launcher");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/usage.json");
}

void DesktopAppScanner::loadUsageStats() {
    QFile f(usageStatsPath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        usage_[it.key()] = it.value().toInt(0);
    }
}

void DesktopAppScanner::saveUsageStats() const {
    QJsonObject obj;
    for (auto it = usage_.begin(); it != usage_.end(); ++it) {
        obj.insert(it.key(), it.value());
    }
    QFile f(usageStatsPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }
}

void DesktopAppScanner::recordLaunch(const QString& appId) {
    usage_[appId] = usage_.value(appId, 0) + 1;
    saveUsageStats();
    for (DesktopApp& app : apps_) {
        if (app.id == appId) {
            app.launchCount = usage_[appId];
            break;
        }
    }
}

QString DesktopAppScanner::cleanExecCommand(const QString& rawExec, QString& outProgram, QStringList& outArgs) {
    outProgram.clear();
    outArgs.clear();

    QStringList tokens;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (int i = 0; i < rawExec.size(); ++i) {
        const QChar c = rawExec.at(i);
        if (escaped) {
            current.append(c);
            escaped = false;
        } else if (c == '\\' && !inSingle) {
            escaped = true;
        } else if (c == '\'' && !inDouble) {
            inSingle = !inSingle;
        } else if (c == '"' && !inSingle) {
            inDouble = !inDouble;
        } else if (c.isSpace() && !inSingle && !inDouble) {
            if (!current.isEmpty()) {
                tokens.append(current);
                current.clear();
            }
        } else {
            current.append(c);
        }
    }
    if (!current.isEmpty()) tokens.append(current);

    QStringList filtered;
    for (const QString& tok : tokens) {
        // Strip XDG field codes (%u, %U, %f, %F, %i, %c, %k, etc.)
        if (tok.size() == 2 && tok.at(0) == '%') continue;
        filtered.append(tok);
    }
    if (filtered.isEmpty()) return {};

    outProgram = filtered.first();
    outArgs = filtered.mid(1);
    return filtered.join(QLatin1Char(' '));
}

void DesktopAppScanner::refresh() {
    apps_.clear();
    const QString home = QDir::homePath();
    const QStringList dirs = {
        home + QStringLiteral("/.local/share/applications"),
        home + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
    };

    const QString currentDesktop = QProcessEnvironment::systemEnvironment()
        .value(QStringLiteral("XDG_CURRENT_DESKTOP"), QStringLiteral("XFCE"))
        .toUpper();

    QSet<QString> seenIds;

    for (const QString& dirPath : dirs) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;

        const QFileInfoList files = dir.entryInfoList({QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable);
        for (const QFileInfo& fi : files) {
            const QString id = fi.fileName();
            if (seenIds.contains(id)) continue;
            seenIds.insert(id);

            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;

            bool inMainSection = false;
            bool hidden = false;
            bool noDisplay = false;
            bool terminal = false;
            QString type, name, genericName, comment, execLine, iconName, tryExec, onlyShowIn, notShowIn, keywordsRaw, categoriesRaw;

            QTextStream in(&f);
            while (!in.atEnd()) {
                const QString line = in.readLine().trimmed();
                if (line.isEmpty() || line.startsWith('#')) continue;
                if (line.startsWith('[')) {
                    inMainSection = (line == QStringLiteral("[Desktop Entry]"));
                    if (!inMainSection && !name.isEmpty()) break;
                    continue;
                }
                if (!inMainSection) continue;
                const int eq = line.indexOf('=');
                if (eq <= 0) continue;
                const QString key = line.left(eq).trimmed();
                const QString val = line.mid(eq + 1).trimmed();

                if (key == QStringLiteral("Type")) type = val;
                else if (key == QStringLiteral("Name")) name = val;
                else if (key == QStringLiteral("GenericName")) genericName = val;
                else if (key == QStringLiteral("Comment")) comment = val;
                else if (key == QStringLiteral("Exec")) execLine = val;
                else if (key == QStringLiteral("TryExec")) tryExec = val;
                else if (key == QStringLiteral("Icon")) iconName = val;
                else if (key == QStringLiteral("Hidden")) hidden = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
                else if (key == QStringLiteral("NoDisplay")) noDisplay = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
                else if (key == QStringLiteral("Terminal")) terminal = (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0);
                else if (key == QStringLiteral("OnlyShowIn")) onlyShowIn = val.toUpper();
                else if (key == QStringLiteral("NotShowIn")) notShowIn = val.toUpper();
                else if (key == QStringLiteral("Keywords")) keywordsRaw = val;
                else if (key == QStringLiteral("Categories")) categoriesRaw = val;
            }

            if (type != QStringLiteral("Application") || hidden || noDisplay || name.isEmpty() || execLine.isEmpty()) {
                continue;
            }
            if (!onlyShowIn.isEmpty() && !onlyShowIn.split(';', Qt::SkipEmptyParts).contains(currentDesktop)) {
                continue;
            }
            if (!notShowIn.isEmpty() && notShowIn.split(';', Qt::SkipEmptyParts).contains(currentDesktop)) {
                continue;
            }
            if (!tryExec.isEmpty()) {
                const bool exists = QFileInfo::exists(tryExec) || !QStandardPaths::findExecutable(tryExec).isEmpty();
                if (!exists) continue;
            }

            QString program;
            QStringList args;
            cleanExecCommand(execLine, program, args);
            if (program.isEmpty()) continue;
            if (program == QStringLiteral("env")) {
                bool foundBin = false;
                for (const QString& arg : args) {
                    if (!arg.contains('=')) {
                        const bool ok = QFileInfo::exists(arg) || !QStandardPaths::findExecutable(arg).isEmpty();
                        if (ok) foundBin = true;
                        break;
                    }
                }
                if (!foundBin) continue;
            } else {
                const bool ok = QFileInfo::exists(program) || !QStandardPaths::findExecutable(program).isEmpty();
                if (!ok) continue;
            }

            DesktopApp app;
            app.id = id;
            app.name = name;
            app.genericName = genericName;
            app.comment = comment;
            app.execRaw = execLine;
            app.desktopFile = fi.absoluteFilePath();
            app.terminal = terminal;
            app.launchCount = usage_.value(id, 0);
            app.keywords = keywordsRaw.split(';', Qt::SkipEmptyParts);
            const QStringList cats = categoriesRaw.split(';', Qt::SkipEmptyParts);
            if (cats.contains(QStringLiteral("Settings")) || cats.contains(QStringLiteral("DesktopSettings"))
                || cats.contains(QStringLiteral("HardwareSettings")) || cats.contains(QStringLiteral("X-XFCE-SettingsDialog"))) {
                app.defaultPriority = 0;
            } else if (cats.contains(QStringLiteral("WebBrowser")) || cats.contains(QStringLiteral("Development"))
                       || cats.contains(QStringLiteral("TerminalEmulator")) || cats.contains(QStringLiteral("FileManager"))) {
                app.defaultPriority = 2;
            } else {
                app.defaultPriority = 1;
            }
            if (!iconName.isEmpty()) {
                app.iconId = QFileInfo::exists(iconName)
                    ? (QStringLiteral("file:") + iconName)
                    : (QStringLiteral("theme:") + iconName);
            } else {
                app.iconId = QStringLiteral("builtin:app");
            }
            apps_.append(app);
        }
    }

    std::sort(apps_.begin(), apps_.end(), [](const DesktopApp& a, const DesktopApp& b) {
        if (a.launchCount != b.launchCount) return a.launchCount > b.launchCount;
        if (a.defaultPriority != b.defaultPriority) return a.defaultPriority > b.defaultPriority;
        return a.name.toLower() < b.name.toLower();
    });
}

bool DesktopAppScanner::launch(const DesktopApp& app) {
    QString prog;
    QStringList args;
    cleanExecCommand(app.execRaw, prog, args);
    if (prog.isEmpty()) return false;

    if (app.terminal) {
        QString term = QStandardPaths::findExecutable(QStringLiteral("xfce4-terminal"));
        if (term.isEmpty()) term = QStandardPaths::findExecutable(QStringLiteral("x-terminal-emulator"));
        if (term.isEmpty()) term = QStandardPaths::findExecutable(QStringLiteral("xterm"));
        if (!term.isEmpty()) {
            const QString fullCmd = prog + (args.isEmpty() ? QString() : (QLatin1Char(' ') + args.join(QLatin1Char(' '))));
            const bool ok = EnvUtils::launchDetached(term, {QStringLiteral("-e"), fullCmd});
            if (ok) recordLaunch(app.id);
            return ok;
        }
    }

    const bool ok = EnvUtils::launchDetached(prog, args);
    if (ok) recordLaunch(app.id);
    return ok;
}
