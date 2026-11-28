#include "settings_manager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStandardPaths>

SettingsManager::SettingsManager(QObject* parent) : QObject(parent) {
    searchPaths_ = {
        QStringLiteral("~/Projects"),
        QStringLiteral("~/Code"),
        QStringLiteral("~/Developer"),
        QStringLiteral("~/workspace"),
        QStringLiteral("~/src"),
    };
    load();
}

QString SettingsManager::configPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/prism-launcher");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/config.json");
}

void SettingsManager::load() {
    QFile f(configPath());
    if (!f.exists()) {
        save();
        return;
    }
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return;
    const QJsonObject obj = doc.object();

    if (obj.contains(QStringLiteral("theme"))) theme_ = obj.value(QStringLiteral("theme")).toString(QStringLiteral("dark"));
    if (obj.contains(QStringLiteral("hotkey"))) hotkey_ = obj.value(QStringLiteral("hotkey")).toString(QStringLiteral("Alt+Space"));
    if (obj.contains(QStringLiteral("autostart"))) autostart_ = obj.value(QStringLiteral("autostart")).toBool(false);
    if (obj.contains(QStringLiteral("maxResults"))) maxResults_ = qBound(5, obj.value(QStringLiteral("maxResults")).toInt(10), 20);
    if (obj.contains(QStringLiteral("searchPaths")) && obj.value(QStringLiteral("searchPaths")).isArray()) {
        QStringList loaded;
        for (const auto& v : obj.value(QStringLiteral("searchPaths")).toArray()) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty()) loaded.append(s);
        }
        if (!loaded.isEmpty()) searchPaths_ = loaded;
    }
}

void SettingsManager::save() const {
    QJsonObject obj;
    obj.insert(QStringLiteral("theme"), theme_);
    obj.insert(QStringLiteral("hotkey"), hotkey_);
    obj.insert(QStringLiteral("autostart"), autostart_);
    obj.insert(QStringLiteral("maxResults"), maxResults_);
    QJsonArray arr;
    for (const QString& p : searchPaths_) arr.append(p);
    obj.insert(QStringLiteral("searchPaths"), arr);

    QFile f(configPath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    }
}

void SettingsManager::setTheme(const QString& theme) {
    if (theme_ == theme) return;
    theme_ = theme;
    save();
    emit settingsChanged();
}

void SettingsManager::setHotkey(const QString& hotkey) {
    const QString cleaned = hotkey.trimmed();
    if (cleaned.isEmpty() || hotkey_ == cleaned) return;
    hotkey_ = cleaned;
    save();
    emit hotkeyChanged(hotkey_);
    emit settingsChanged();
}

void SettingsManager::setSearchPaths(const QStringList& paths) {
    searchPaths_ = paths;
    save();
    emit settingsChanged();
}

void SettingsManager::setAutostart(bool enabled) {
    if (autostart_ == enabled) return;
    autostart_ = enabled;
    save();
    syncAutostartFile();
    emit settingsChanged();
}

void SettingsManager::setMaxResults(int maxResults) {
    maxResults_ = qBound(5, maxResults, 20);
    save();
    emit settingsChanged();
}

void SettingsManager::saveFromUi(const QString& theme, const QString& hotkey, const QString& searchPathsCsv, bool autostart) {
    bool hkChanged = (!hotkey.trimmed().isEmpty() && hotkey.trimmed() != hotkey_);
    if (!theme.trimmed().isEmpty()) theme_ = theme.trimmed();
    if (hkChanged) hotkey_ = hotkey.trimmed();

    QStringList parsed;
    for (const QString& part : searchPathsCsv.split(',')) {
        const QString t = part.trimmed();
        if (!t.isEmpty()) parsed.append(t);
    }
    if (!parsed.isEmpty()) searchPaths_ = parsed;

    autostart_ = autostart;
    save();
    syncAutostartFile();
    if (hkChanged) emit hotkeyChanged(hotkey_);
    emit settingsChanged();
}

void SettingsManager::syncAutostartFile() const {
    const QString autoDir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart");
    QDir().mkpath(autoDir);
    const QString desktopPath = autoDir + QStringLiteral("/prism-launcher.desktop");
    if (!autostart_) {
        QFile::remove(desktopPath);
        return;
    }

    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString appImage = env.value(QStringLiteral("APPIMAGE"));
    const QString appDir = env.value(QStringLiteral("APPDIR"));
    const QString selfExe = QCoreApplication::applicationFilePath();
    // Only trust APPIMAGE when this binary itself is executing inside APPDIR;
    // otherwise ignore leaked APPIMAGE from parent launchers (e.g. T3 Code).
    const bool runningOwnAppImage =
        !appImage.isEmpty() && !appDir.isEmpty() &&
        selfExe.startsWith(appDir + QLatin1Char('/')) &&
        QFileInfo::exists(appImage);
    const QString execBin = runningOwnAppImage ? appImage : selfExe;

    QFile f(desktopPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QByteArray content = QStringLiteral(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Prism Launcher\n"
            "Comment=Raycast-style command launcher\n"
            "Exec=\"%1\" --background\n"
            "Icon=prism-launcher\n"
            "Terminal=false\n"
            "X-GNOME-Autostart-enabled=true\n"
        ).arg(execBin).toUtf8();
        f.write(content);
    }
}
