#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class SettingsManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY settingsChanged)
    Q_PROPERTY(QString hotkey READ hotkey WRITE setHotkey NOTIFY settingsChanged)
    Q_PROPERTY(QStringList searchPaths READ searchPaths WRITE setSearchPaths NOTIFY settingsChanged)
    Q_PROPERTY(bool autostart READ autostart WRITE setAutostart NOTIFY settingsChanged)
    Q_PROPERTY(int maxResults READ maxResults WRITE setMaxResults NOTIFY settingsChanged)

public:
    explicit SettingsManager(QObject* parent = nullptr);

    QString theme() const { return theme_; }
    QString hotkey() const { return hotkey_; }
    QStringList searchPaths() const { return searchPaths_; }
    bool autostart() const { return autostart_; }
    int maxResults() const { return maxResults_; }

    void setTheme(const QString& theme);
    void setHotkey(const QString& hotkey);
    void setSearchPaths(const QStringList& paths);
    void setAutostart(bool enabled);
    void setMaxResults(int maxResults);

    Q_INVOKABLE void saveFromUi(const QString& theme, const QString& hotkey, const QString& searchPathsCsv, bool autostart);
    Q_INVOKABLE QString searchPathsCsv() const { return searchPaths_.join(QStringLiteral(", ")); }

signals:
    void settingsChanged();
    void hotkeyChanged(const QString& newHotkey);

private:
    void load();
    void save() const;
    void syncAutostartFile() const;
    static QString configPath();

    QString theme_ = QStringLiteral("dark");
    QString hotkey_ = QStringLiteral("Alt+Space");
    QStringList searchPaths_;
    bool autostart_ = false;
    int maxResults_ = 10;
};
