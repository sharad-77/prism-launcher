#pragma once

#include "calculator_engine.h"
#include "clipboard_manager.h"
#include "desktop_apps.h"
#include "project_scanner.h"
#include "settings_manager.h"
#include "window_manager.h"

#include <QAbstractListModel>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>

struct LauncherEntry {
    QString id;
    QString kind;        // "calc", "app", "window", "project", "clipboard", "command", "web", "file", "mode"
    QString title;
    QString subtitle;
    QString iconId;
    QString section;     // "Calculator", "Suggestions", "Applications", "Window Management", "Open Windows", "Workspaces & Projects", "Clipboard History", "Commands & Web"
    QString badge;       // right-side tag e.g. "Application", "Window", "Workspace"
    QString actionHint;  // footer CTA e.g. "Open", "Copy", "Focus", "Run", "Paste"
    QString previewTitle;
    QString previewBody;
    QVariantList previewMeta;  // list of {label, value}
    QString payload;
    QString extra;
    int intPayload = -1;
    unsigned long winId = 0;
    int score = 0;
};

struct ActionItem {
    QString actionId;
    QString label;
    QString shortcut;
    QString iconId;
    bool destructive = false;
};

class LauncherModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        TitleRole = Qt::UserRole + 1,
        SubtitleRole,
        IconRole,
        KindRole,
        SectionRole,
        ShowSectionRole,
        BadgeRole,
        ShortcutRole,
        ActionHintRole,
        PreviewTitleRole,
        PreviewBodyRole,
        PreviewMetaRole,
    };

    explicit LauncherModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(const QList<LauncherEntry>& entries);
    const QList<LauncherEntry>& entries() const { return entries_; }
    const LauncherEntry* entryAt(int row) const;

private:
    QList<LauncherEntry> entries_;
};

class ActionsModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        ActionIdRole = Qt::UserRole + 1,
        LabelRole,
        ShortcutRole,
        IconRole,
        DestructiveRole,
    };

    explicit ActionsModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setActions(const QList<ActionItem>& actions);
    const ActionItem* actionAt(int row) const;

private:
    QList<ActionItem> actions_;
};

class LauncherController : public QObject {
    Q_OBJECT

    Q_PROPERTY(LauncherModel* resultsModel READ resultsModel CONSTANT)
    Q_PROPERTY(ActionsModel* actionsModel READ actionsModel CONSTANT)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(QString modeLabel READ modeLabel NOTIFY modeChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY selectedIndexChanged)
    Q_PROPERTY(bool calcVisible READ calcVisible NOTIFY calcChanged)
    Q_PROPERTY(QString calcExpression READ calcExpression NOTIFY calcChanged)
    Q_PROPERTY(QString calcResult READ calcResult NOTIFY calcChanged)
    Q_PROPERTY(QString calcCategory READ calcCategory NOTIFY calcChanged)
    Q_PROPERTY(bool previewVisible READ previewVisible WRITE setPreviewVisible NOTIFY previewChanged)
    Q_PROPERTY(QString currentPreviewTitle READ currentPreviewTitle NOTIFY selectedItemDataChanged)
    Q_PROPERTY(QString currentPreviewBody READ currentPreviewBody NOTIFY selectedItemDataChanged)
    Q_PROPERTY(QVariantList currentPreviewMeta READ currentPreviewMeta NOTIFY selectedItemDataChanged)
    Q_PROPERTY(QString primaryActionLabel READ primaryActionLabel NOTIFY selectedItemDataChanged)
    Q_PROPERTY(QString footerStatus READ footerStatus NOTIFY footerStatusChanged)
    Q_PROPERTY(QString hotkeyWarning READ hotkeyWarning NOTIFY hotkeyWarningChanged)
    Q_PROPERTY(bool windowVisible READ windowVisible NOTIFY windowVisibilityChanged)
    Q_PROPERTY(bool actionsOpen READ actionsOpen WRITE setActionsOpen NOTIFY actionsOpenChanged)
    Q_PROPERTY(bool settingsOpen READ settingsOpen WRITE setSettingsOpen NOTIFY settingsOpenChanged)
    Q_PROPERTY(int actionSelectedIndex READ actionSelectedIndex WRITE setActionSelectedIndex NOTIFY actionSelectedIndexChanged)

public:
    explicit LauncherController(SettingsManager* settings, QObject* parent = nullptr);

    LauncherModel* resultsModel() { return &resultsModel_; }
    ActionsModel* actionsModel() { return &actionsModel_; }

    QString query() const { return query_; }
    void setQuery(const QString& q);

    QString mode() const { return mode_; }
    QString modeLabel() const;

    int selectedIndex() const { return selectedIndex_; }
    Q_INVOKABLE void setSelectedIndex(int idx);

    bool calcVisible() const { return calc_.valid; }
    QString calcExpression() const { return calc_.expression; }
    QString calcResult() const { return calc_.result; }
    QString calcCategory() const { return calc_.category; }

    bool previewVisible() const { return previewOpen_ || mode_ == QStringLiteral("clipboard") || mode_ == QStringLiteral("files"); }
    Q_INVOKABLE void setPreviewVisible(bool v);

    QString currentPreviewTitle() const;
    QString currentPreviewBody() const;
    QVariantList currentPreviewMeta() const;
    QString primaryActionLabel() const;
    QString footerStatus() const { return footerStatus_; }
    QString hotkeyWarning() const { return hotkeyWarning_; }
    void setHotkeyWarning(const QString& warning);
    void showToast(const QString& msg);

    bool windowVisible() const { return windowVisible_; }
    bool actionsOpen() const { return actionsOpen_; }
    Q_INVOKABLE void setActionsOpen(bool open);
    bool settingsOpen() const { return settingsOpen_; }
    Q_INVOKABLE void setSettingsOpen(bool open);
    int actionSelectedIndex() const { return actionSelectedIndex_; }
    Q_INVOKABLE void setActionSelectedIndex(int idx);

    void setLauncherWindowId(unsigned long wid) { launcherWinId_ = wid; }

    Q_INVOKABLE void showLauncher(const QString& initialMode = QStringLiteral("root"));
    Q_INVOKABLE void hideLauncher();
    Q_INVOKABLE void toggleLauncher();
    Q_INVOKABLE void exitMode();
    Q_INVOKABLE void moveSelection(int delta);
    Q_INVOKABLE void activateIndex(int row);
    Q_INVOKABLE void activateCurrent();
    Q_INVOKABLE void openActionsForSelected();
    Q_INVOKABLE void executeActionIndex(int row);
    Q_INVOKABLE void moveActionSelection(int delta);
    Q_INVOKABLE void copyCalculatorResult();
    Q_INVOKABLE void refreshAll();

signals:
    void queryChanged();
    void modeChanged();
    void selectedIndexChanged();
    void calcChanged();
    void previewChanged();
    void selectedItemDataChanged();
    void footerStatusChanged();
    void hotkeyWarningChanged();
    void windowVisibilityChanged();
    void requestShowOnActiveScreen();
    void requestHideWindow();
    void actionsOpenChanged();
    void settingsOpenChanged();
    void actionSelectedIndexChanged();

private:
    void rebuildResults();
    void selectAfterRebuild(int count);
    void rebuildActions();
    void enterMode(const QString& mode, const QString& remainingQuery = {});

    static int fuzzyScore(const QString& query, const QString& title, const QString& extra = {});

    SettingsManager* settings_;
    DesktopAppScanner appScanner_;
    ClipboardManager clipboard_;
    ProjectScanner projectScanner_;
    QList<EditorTarget> editors_;

    LauncherModel resultsModel_;
    ActionsModel actionsModel_;

    QString query_;
    QString mode_ = QStringLiteral("root");
    QString defaultProjectEditor_ = QStringLiteral("code");
    int selectedIndex_ = 0;
    CalcResult calc_;
    bool previewOpen_ = false;
    bool windowVisible_ = false;
    bool actionsOpen_ = false;
    bool settingsOpen_ = false;
    int actionSelectedIndex_ = 0;
    QString footerStatus_;
    QString hotkeyWarning_;
    unsigned long lastActiveWinId_ = 0;
    unsigned long launcherWinId_ = 0;
};
