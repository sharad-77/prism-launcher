#include "launcher_controller.h"
#include "env_utils.h"
#include "x11_hotkey.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <algorithm>

// ================= LauncherModel =================

LauncherModel::LauncherModel(QObject* parent) : QAbstractListModel(parent) {}

int LauncherModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : entries_.size();
}

QVariant LauncherModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= entries_.size()) return {};
    const LauncherEntry& e = entries_.at(index.row());
    switch (role) {
        case TitleRole: return e.title;
        case SubtitleRole: return e.subtitle;
        case IconRole: return e.iconId;
        case KindRole: return e.kind;
        case SectionRole: return e.section;
        case ShowSectionRole:
            return index.row() == 0 || entries_.at(index.row() - 1).section != e.section;
        case BadgeRole: return e.badge;
        case ShortcutRole:
            if (index.row() < 9) return QStringLiteral("Alt+%1").arg(index.row() + 1);
            return QString();
        case ActionHintRole: return e.actionHint;
        case PreviewTitleRole: return e.previewTitle;
        case PreviewBodyRole: return e.previewBody;
        case PreviewMetaRole: return e.previewMeta;
        default: return {};
    }
}

QHash<int, QByteArray> LauncherModel::roleNames() const {
    return {
        {TitleRole, "title"},
        {SubtitleRole, "subtitle"},
        {IconRole, "iconId"},
        {KindRole, "kind"},
        {SectionRole, "section"},
        {ShowSectionRole, "showSection"},
        {BadgeRole, "badge"},
        {ShortcutRole, "shortcutBadge"},
        {ActionHintRole, "actionHint"},
        {PreviewTitleRole, "previewTitle"},
        {PreviewBodyRole, "previewBody"},
        {PreviewMetaRole, "previewMeta"},
    };
}

void LauncherModel::setEntries(const QList<LauncherEntry>& entries) {
    beginResetModel();
    entries_ = entries;
    endResetModel();
}

const LauncherEntry* LauncherModel::entryAt(int row) const {
    if (row < 0 || row >= entries_.size()) return nullptr;
    return &entries_.at(row);
}

// ================= ActionsModel =================

ActionsModel::ActionsModel(QObject* parent) : QAbstractListModel(parent) {}

int ActionsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : actions_.size();
}

QVariant ActionsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= actions_.size()) return {};
    const ActionItem& a = actions_.at(index.row());
    switch (role) {
        case ActionIdRole: return a.actionId;
        case LabelRole: return a.label;
        case ShortcutRole: return a.shortcut;
        case IconRole: return a.iconId;
        case DestructiveRole: return a.destructive;
        default: return {};
    }
}

QHash<int, QByteArray> ActionsModel::roleNames() const {
    return {
        {ActionIdRole, "actionId"},
        {LabelRole, "label"},
        {ShortcutRole, "shortcut"},
        {IconRole, "iconId"},
        {DestructiveRole, "destructive"},
    };
}

void ActionsModel::setActions(const QList<ActionItem>& actions) {
    beginResetModel();
    actions_ = actions;
    endResetModel();
}

const ActionItem* ActionsModel::actionAt(int row) const {
    if (row < 0 || row >= actions_.size()) return nullptr;
    return &actions_.at(row);
}

// ================= LauncherController =================

LauncherController::LauncherController(SettingsManager* settings, QObject* parent)
    : QObject(parent), settings_(settings) {
    editors_ = ProjectScanner::availableEditors();
    if (!editors_.isEmpty()) defaultProjectEditor_ = editors_.first().id;
    projectScanner_.refresh(settings_->searchPaths());
    connect(&clipboard_, &ClipboardManager::historyChanged, this, [this]() {
        if (windowVisible_ && mode_ == QStringLiteral("clipboard")) {
            rebuildResults();
        }
    });
    connect(settings_, &SettingsManager::settingsChanged, this, [this]() {
        projectScanner_.refresh(settings_->searchPaths());
        rebuildResults();
    });
    rebuildResults();
    footerStatus_ = QStringLiteral("%1 Apps · Ready").arg(appScanner_.apps().size());
}

QString LauncherController::modeLabel() const {
    if (mode_ == QStringLiteral("windows")) return QStringLiteral("Windows");
    if (mode_ == QStringLiteral("clipboard")) return QStringLiteral("Clipboard");
    if (mode_ == QStringLiteral("projects")) {
        for (const auto& ed : editors_) {
            if (ed.id == defaultProjectEditor_) return ed.label;
        }
        return QStringLiteral("Workspaces");
    }
    if (mode_ == QStringLiteral("files")) return QStringLiteral("Files");
    return {};
}

int LauncherController::fuzzyScore(const QString& query, const QString& title, const QString& extra) {
    const QString q = query.trimmed().toLower();
    if (q.isEmpty()) return 10;
    const QString t = title.toLower();
    const QString ex = extra.toLower();
    if (t == q) return 1000;
    if (t.startsWith(q)) return 850;
    if (t.contains(QLatin1Char(' ') + q) || t.contains(QLatin1Char('-') + q) || t.contains(QLatin1Char('_') + q)) return 760;
    if (t.contains(q)) return 650;

    // Sequential subsequence match (Raycast fuzzy feel)
    int qi = 0;
    int consec = 0;
    int bestConsec = 0;
    for (int ti = 0; ti < t.size() && qi < q.size(); ++ti) {
        if (t.at(ti) == q.at(qi)) {
            ++qi;
            ++consec;
            bestConsec = qMax(bestConsec, consec);
        } else {
            consec = 0;
        }
    }
    if (qi == q.size()) return 420 + bestConsec * 15 - (t.size() / 4);

    // Token match across title + extra metadata
    const QStringList tokens = q.split(' ', Qt::SkipEmptyParts);
    if (!tokens.isEmpty()) {
        bool allHit = true;
        for (const QString& tok : tokens) {
            if (!t.contains(tok) && !ex.contains(tok)) { allHit = false; break; }
        }
        if (allHit) return 380;
    }
    return -1;
}

void LauncherController::setQuery(const QString& q) {
    if (query_ == q) return;
    query_ = q;
    emit queryChanged();

    // Detect Raycast-like mode prefixes cleanly when typing from Root mode
    if (mode_ == QStringLiteral("root")) {
        if (q.startsWith(QStringLiteral("w "), Qt::CaseInsensitive)) {
            enterMode(QStringLiteral("windows"), q.mid(2));
            return;
        }
        if (q.startsWith(QStringLiteral("cb "), Qt::CaseInsensitive)) {
            enterMode(QStringLiteral("clipboard"), q.mid(3));
            return;
        }
        if (q.startsWith(QStringLiteral("code "), Qt::CaseInsensitive)) {
            defaultProjectEditor_ = QStringLiteral("code");
            enterMode(QStringLiteral("projects"), q.mid(5));
            return;
        }
        if (q.startsWith(QStringLiteral("cur "), Qt::CaseInsensitive)) {
            defaultProjectEditor_ = QStringLiteral("cursor");
            enterMode(QStringLiteral("projects"), q.mid(4));
            return;
        }
        if (q.startsWith(QStringLiteral("ag "), Qt::CaseInsensitive)) {
            defaultProjectEditor_ = QStringLiteral("antigravity");
            enterMode(QStringLiteral("projects"), q.mid(3));
            return;
        }
        if (q.startsWith(QStringLiteral("f "), Qt::CaseInsensitive)) {
            enterMode(QStringLiteral("files"), q.mid(2));
            return;
        }
    }

    actionsOpen_ = false;
    emit actionsOpenChanged();
    rebuildResults();
}

void LauncherController::enterMode(const QString& mode, const QString& remainingQuery) {
    mode_ = mode;
    query_ = remainingQuery;
    actionsOpen_ = false;
    emit modeChanged();
    emit queryChanged();
    emit previewChanged();
    emit actionsOpenChanged();
    rebuildResults();
}

void LauncherController::exitMode() {
    if (mode_ == QStringLiteral("root")) return;
    mode_ = QStringLiteral("root");
    query_.clear();
    emit modeChanged();
    emit queryChanged();
    emit previewChanged();
    rebuildResults();
}

void LauncherController::setSelectedIndex(int idx) {
    const int count = resultsModel_.rowCount();
    const int bounded = count > 0 ? qBound(0, idx, count - 1) : -1;
    if (selectedIndex_ == bounded && count > 0) return;
    selectedIndex_ = bounded;
    emit selectedIndexChanged();
    emit selectedItemDataChanged();
    rebuildActions();
}

void LauncherController::selectAfterRebuild(int count) {
    selectedIndex_ = count > 0 ? 0 : -1;
    emit selectedIndexChanged();
    emit selectedItemDataChanged();
    rebuildActions();
}

void LauncherController::moveSelection(int delta) {
    if (actionsOpen_) {
        moveActionSelection(delta);
        return;
    }
    const int count = resultsModel_.rowCount();
    if (count == 0) return;
    int next = (selectedIndex_ + delta + count) % count;
    setSelectedIndex(next);
}

void LauncherController::setPreviewVisible(bool v) {
    if (previewOpen_ == v) return;
    previewOpen_ = v;
    emit previewChanged();
}

void LauncherController::setActionsOpen(bool open) {
    if (actionsOpen_ == open) return;
    actionsOpen_ = open;
    if (actionsOpen_) {
        rebuildActions();
        actionSelectedIndex_ = 0;
        emit actionSelectedIndexChanged();
    }
    emit actionsOpenChanged();
}

void LauncherController::setSettingsOpen(bool open) {
    if (settingsOpen_ == open) return;
    settingsOpen_ = open;
    emit settingsOpenChanged();
}

void LauncherController::setActionSelectedIndex(int idx) {
    const int count = actionsModel_.rowCount();
    const int bounded = count > 0 ? qBound(0, idx, count - 1) : 0;
    if (actionSelectedIndex_ == bounded) return;
    actionSelectedIndex_ = bounded;
    emit actionSelectedIndexChanged();
}

void LauncherController::moveActionSelection(int delta) {
    const int count = actionsModel_.rowCount();
    if (count == 0) return;
    setActionSelectedIndex((actionSelectedIndex_ + delta + count) % count);
}

void LauncherController::showToast(const QString& msg) {
    footerStatus_ = msg;
    emit footerStatusChanged();
}

void LauncherController::setHotkeyWarning(const QString& warning) {
    if (hotkeyWarning_ == warning) return;
    hotkeyWarning_ = warning;
    emit hotkeyWarningChanged();
}

QString LauncherController::currentPreviewTitle() const {
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    return e ? (e->previewTitle.isEmpty() ? e->title : e->previewTitle) : QString();
}

QString LauncherController::currentPreviewBody() const {
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    return e ? e->previewBody : QString();
}

QVariantList LauncherController::currentPreviewMeta() const {
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    return e ? e->previewMeta : QVariantList();
}

QString LauncherController::primaryActionLabel() const {
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    return (e && !e->actionHint.isEmpty()) ? e->actionHint : QStringLiteral("Open");
}

void LauncherController::showLauncher(const QString& initialMode) {
    lastActiveWinId_ = X11HotkeyManager::activeWindowId();
    if (lastActiveWinId_ == launcherWinId_) lastActiveWinId_ = 0;

    appScanner_.refresh();
    projectScanner_.refresh(settings_->searchPaths());

    mode_ = initialMode.isEmpty() ? QStringLiteral("root") : initialMode;
    query_.clear();
    actionsOpen_ = false;
    settingsOpen_ = false;
    windowVisible_ = true;

    emit modeChanged();
    emit queryChanged();
    emit previewChanged();
    emit actionsOpenChanged();
    emit settingsOpenChanged();
    emit windowVisibilityChanged();

    rebuildResults();
    emit requestShowOnActiveScreen();
}

void LauncherController::hideLauncher() {
    windowVisible_ = false;
    actionsOpen_ = false;
    settingsOpen_ = false;
    emit actionsOpenChanged();
    emit settingsOpenChanged();
    emit windowVisibilityChanged();
    emit requestHideWindow();
}

void LauncherController::toggleLauncher() {
    if (windowVisible_) hideLauncher();
    else showLauncher();
}

void LauncherController::refreshAll() {
    appScanner_.refresh();
    projectScanner_.refresh(settings_->searchPaths());
    rebuildResults();
    showToast(QStringLiteral("Refreshed %1 apps & %2 projects").arg(appScanner_.apps().size()).arg(projectScanner_.projects().size()));
}

void LauncherController::copyCalculatorResult() {
    if (!calc_.valid) return;
    clipboard_.copyText(calc_.result);
    showToast(QStringLiteral("Copied: %1").arg(calc_.result));
    hideLauncher();
}

void LauncherController::rebuildResults() {
    QList<LauncherEntry> items;
    const QString q = query_.trimmed();

    auto mkMeta = [](const QList<QPair<QString, QString>>& pairs) {
        QVariantList out;
        for (const auto& p : pairs) {
            QVariantMap m;
            m.insert(QStringLiteral("label"), p.first);
            m.insert(QStringLiteral("value"), p.second);
            out.append(m);
        }
        return out;
    };

    // 1. Evaluate inline calculator only in Root mode
    if (mode_ == QStringLiteral("root")) {
        calc_ = CalculatorEngine::evaluate(q);
    } else {
        calc_ = {};
    }
    emit calcChanged();

    // 2. Scoped Modes
    if (mode_ == QStringLiteral("clipboard")) {
        const auto& hist = clipboard_.entries();
        for (int i = 0; i < hist.size(); ++i) {
            const ClipboardEntry& c = hist.at(i);
            const int sc = fuzzyScore(q, c.text);
            if (sc < 0) continue;
            LauncherEntry e;
            e.kind = QStringLiteral("clipboard");
            e.title = c.preview;
            e.subtitle = QStringLiteral("%1 · %2ch")
                             .arg(QDateTime::fromMSecsSinceEpoch(c.timestampMs).toString(QStringLiteral("hh:mm AP")))
                             .arg(c.charCount);
            e.iconId = QStringLiteral("builtin:clipboard");
            e.section = QStringLiteral("Clipboard History");
            e.badge = QStringLiteral("%1 lines").arg(c.lineCount);
            e.actionHint = QStringLiteral("Paste");
            e.previewTitle = QStringLiteral("Clipboard Snippet");
            e.previewBody = c.text;
            e.previewMeta = mkMeta({
                {QStringLiteral("Characters"), QString::number(c.charCount)},
                {QStringLiteral("Lines"), QString::number(c.lineCount)},
                {QStringLiteral("Copied At"), QDateTime::fromMSecsSinceEpoch(c.timestampMs).toString(QStringLiteral("hh:mm:ss AP"))},
            });
            e.intPayload = i;
            e.score = sc;
            items.append(e);
            if (items.size() >= 30) break;
        }
        resultsModel_.setEntries(items);
        selectAfterRebuild(items.size());
        return;
    }

    if (mode_ == QStringLiteral("windows")) {
        const auto wins = WindowManager::listOpenWindows(launcherWinId_);
        for (const auto& w : wins) {
            const int sc = fuzzyScore(q, w.title, w.appName + ' ' + w.monitorLabel);
            if (sc < 0) continue;
            LauncherEntry e;
            e.kind = QStringLiteral("window");
            e.title = w.title;
            e.subtitle = QStringLiteral("%1 · %2 · %3").arg(w.appName, w.monitorLabel, w.workspace < 0 ? QStringLiteral("Pinned") : QStringLiteral("WS %1").arg(w.workspace));
            e.iconId = w.iconId;
            e.section = QStringLiteral("Open Windows");
            e.badge = w.monitorLabel;
            e.actionHint = QStringLiteral("Focus");
            e.winId = w.winId;
            e.payload = w.wmClass;
            e.previewTitle = w.title;
            e.previewBody = QStringLiteral("Active window on %1").arg(w.monitorLabel);
            e.previewMeta = mkMeta({
                {QStringLiteral("Application"), w.appName},
                {QStringLiteral("Monitor"), w.monitorLabel},
                {QStringLiteral("Workspace"), w.workspace < 0 ? QStringLiteral("All") : QString::number(w.workspace)},
                {QStringLiteral("Window ID"), QStringLiteral("0x%1").arg(w.winId, 0, 16)},
            });
            e.score = sc;
            items.append(e);
        }
        std::sort(items.begin(), items.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });
        resultsModel_.setEntries(items);
        selectAfterRebuild(items.size());
        return;
    }

    if (mode_ == QStringLiteral("projects")) {
        QString editorLabel = QStringLiteral("Code");
        QString editorIcon = QStringLiteral("builtin:workspace");
        for (const auto& ed : editors_) {
            if (ed.id == defaultProjectEditor_) {
                editorLabel = ed.label;
                editorIcon = ed.iconId;
                break;
            }
        }
        for (const auto& p : projectScanner_.projects()) {
            const int sc = fuzzyScore(q, p.name, p.shortPath);
            if (sc < 0) continue;
            LauncherEntry e;
            e.kind = QStringLiteral("project");
            e.title = p.name;
            e.subtitle = p.shortPath;
            e.iconId = editorIcon;
            e.section = QStringLiteral("Open in %1").arg(editorLabel);
            e.badge = p.kind;
            e.actionHint = QStringLiteral("Open");
            e.payload = p.path;
            e.extra = defaultProjectEditor_;
            e.previewTitle = p.name;
            e.previewBody = p.shortPath;
            e.previewMeta = mkMeta({
                {QStringLiteral("Type"), p.kind},
                {QStringLiteral("Target IDE"), editorLabel},
                {QStringLiteral("Location"), p.shortPath},
            });
            e.score = sc + (p.kind == QStringLiteral("Workspace") ? 20 : 10);
            items.append(e);
        }
        std::sort(items.begin(), items.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });
        if (items.size() > 25) items.resize(25);
        resultsModel_.setEntries(items);
        selectAfterRebuild(items.size());
        return;
    }

    if (mode_ == QStringLiteral("files")) {
        const QString home = QDir::homePath();
        QStringList searchRoots = {
            home + QStringLiteral("/Desktop"),
            home + QStringLiteral("/Documents"),
            home + QStringLiteral("/Downloads"),
        };
        for (const QString& raw : settings_->searchPaths()) {
            QString expanded = raw;
            if (expanded.startsWith(QStringLiteral("~/"))) {
                expanded = home + expanded.mid(1);
            }
            if (!searchRoots.contains(expanded)) {
                searchRoots.append(expanded);
            }
        }
        int checked = 0;
        for (const QString& root : searchRoots) {
            if (!QDir(root).exists()) continue;
            QDirIterator it(root, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext() && items.size() < 20 && checked < 2500) {
                const QString path = it.next();
                ++checked;
                if (path.contains(QStringLiteral("/node_modules/")) || path.contains(QStringLiteral("/.git/"))) continue;
                const QFileInfo fi = it.fileInfo();
                const int sc = fuzzyScore(q, fi.fileName(), path);
                if (sc < 0) continue;
                LauncherEntry e;
                e.kind = QStringLiteral("file");
                e.title = fi.fileName();
                e.subtitle = ProjectScanner::shortenHome(fi.absoluteFilePath());
                e.iconId = fi.isDir() ? QStringLiteral("builtin:folder") : QStringLiteral("theme:text-x-generic");
                e.section = QStringLiteral("Files & Folders");
                e.badge = fi.isDir() ? QStringLiteral("Folder") : QStringLiteral("File");
                e.actionHint = QStringLiteral("Open");
                e.payload = fi.absoluteFilePath();
                e.previewTitle = fi.fileName();
                e.previewBody = fi.isDir() ? QStringLiteral("Directory: ") + e.subtitle
                                           : QStringLiteral("Size: %1 KB\nPath: %2").arg(qMax<qint64>(1, fi.size() / 1024)).arg(e.subtitle);
                e.previewMeta = mkMeta({
                    {QStringLiteral("Kind"), e.badge},
                    {QStringLiteral("Modified"), fi.lastModified().toString(QStringLiteral("yyyy-MM-dd hh:mm"))},
                    {QStringLiteral("Path"), e.subtitle},
                });
                e.score = sc;
                items.append(e);
            }
        }
        std::sort(items.begin(), items.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });
        resultsModel_.setEntries(items);
        selectAfterRebuild(items.size());
        return;
    }

    // 3. Root Search Mode
    if (calc_.valid) {
        LauncherEntry ce;
        ce.kind = QStringLiteral("calc");
        ce.title = calc_.result;
        ce.subtitle = calc_.expression;
        ce.iconId = QStringLiteral("builtin:calc");
        ce.section = QStringLiteral("Calculator");
        ce.badge = calc_.category;
        ce.actionHint = QStringLiteral("Copy");
        ce.payload = calc_.result;
        ce.extra = calc_.expression;
        ce.previewTitle = calc_.result;
        ce.previewBody = QStringLiteral("%1 = %2").arg(calc_.expression, calc_.result);
        ce.score = 2000;
        items.append(ce);
    }

    // Built-in Raycast-like Quick Modes & Window / System Commands
    struct CmdDef { const char* id; const char* title; const char* sub; const char* icon; const char* section; const char* badge; const char* hint; };
    const CmdDef kBuiltins[] = {
        {"mode:clipboard", "Clipboard History", "Search and paste recent copied snippets (cb )", "builtin:clipboard", "Suggestions", "Command", "Open"},
        {"mode:windows", "Switch Open Window", "Focus or tile windows across monitors (w )", "builtin:window", "Suggestions", "Command", "Open"},
        {"mode:projects:code", "Code - OSS Workspaces", "Open a repo or .code-workspace in Code - OSS (code )", "builtin:workspace", "Suggestions", "Command", "Open"},
        {"mode:projects:cursor", "Cursor Workspaces", "Open a repo or workspace in Cursor (cur )", "builtin:workspace", "Commands", "Command", "Open"},
        {"mode:projects:antigravity", "Antigravity IDE Workspaces", "Open a repo or workspace in Antigravity IDE (ag )", "builtin:workspace", "Commands", "Command", "Open"},
        {"mode:files", "Search Files & Folders", "Quick search home documents and projects (f )", "builtin:folder", "Commands", "Command", "Open"},
        {"win:left", "Window: Left Half", "Snap active window to left half of monitor", "builtin:window", "Window Management", "Window", "Run"},
        {"win:right", "Window: Right Half", "Snap active window to right half of monitor", "builtin:window", "Window Management", "Window", "Run"},
        {"win:max", "Window: Maximize", "Maximize active window on current monitor", "builtin:window", "Window Management", "Window", "Run"},
        {"win:center", "Window: Center", "Center and resize active window cleanly", "builtin:window", "Window Management", "Window", "Run"},
        {"win:nextmon", "Window: Move to Other Monitor", "Move active window to your second screen", "builtin:window", "Window Management", "Window", "Run"},
        {"win:min", "Window: Minimize", "Minimize active window", "builtin:window", "Window Management", "Window", "Run"},
        {"sys:terminal", "Open Terminal", "Launch a clean Xfce Terminal", "builtin:terminal", "System", "Command", "Run"},
        {"sys:lock", "System: Lock Screen", "Lock the desktop session (xflock4)", "builtin:power", "System", "System", "Run"},
        {"sys:trash", "System: Empty Trash", "Permanently remove files from Trash", "builtin:power", "System", "System", "Run"},
        {"sys:refresh", "Reload Apps & Workspaces", "Rescan .desktop entries and repositories", "builtin:gear", "System", "Command", "Run"},
        {"sys:prefs", "Prism Preferences", "Change theme, hotkey, and search folders", "builtin:gear", "System", "Command", "Open"},
    };

    if (q.isEmpty()) {
        // Empty root view: Top Frequent Apps + Suggestions (just like Raycast home!)
        int appCount = 0;
        for (const DesktopApp& app : appScanner_.apps()) {
            LauncherEntry e;
            e.kind = QStringLiteral("app");
            e.id = app.id;
            e.title = app.name;
            e.subtitle = !app.comment.isEmpty() ? app.comment : app.genericName;
            e.iconId = app.iconId;
            e.section = QStringLiteral("Frequent Apps");
            e.badge = QStringLiteral("Application");
            e.actionHint = QStringLiteral("Open");
            e.payload = app.id;
            e.previewTitle = app.name;
            e.previewBody = e.subtitle;
            e.previewMeta = mkMeta({
                {QStringLiteral("Desktop File"), ProjectScanner::shortenHome(app.desktopFile)},
                {QStringLiteral("Launches"), QString::number(app.launchCount)},
            });
            items.append(e);
            if (++appCount >= 5) break;
        }
        for (int i = 0; i < 6; ++i) {
            const auto& c = kBuiltins[i];
            LauncherEntry e;
            e.kind = QStringLiteral("command");
            e.id = QLatin1String(c.id);
            e.title = QLatin1String(c.title);
            e.subtitle = QLatin1String(c.sub);
            e.iconId = QLatin1String(c.icon);
            e.section = QStringLiteral("Commands & Modes");
            e.badge = QLatin1String(c.badge);
            e.actionHint = QLatin1String(c.hint);
            e.payload = QLatin1String(c.id);
            items.append(e);
        }
        resultsModel_.setEntries(items);
        selectAfterRebuild(items.size());
        return;
    }

    // Scored search across Apps, Commands, Windows, Projects
    QList<LauncherEntry> appMatches;
    for (const DesktopApp& app : appScanner_.apps()) {
        const int sc = fuzzyScore(q, app.name, app.genericName + ' ' + app.comment + ' ' + app.keywords.join(' '));
        if (sc < 0) continue;
        LauncherEntry e;
        e.kind = QStringLiteral("app");
        e.id = app.id;
        e.title = app.name;
        e.subtitle = !app.comment.isEmpty() ? app.comment : app.genericName;
        e.iconId = app.iconId;
        e.section = QStringLiteral("Applications");
        e.badge = QStringLiteral("Application");
        e.actionHint = QStringLiteral("Open");
        e.payload = app.id;
        e.previewTitle = app.name;
        e.previewBody = e.subtitle;
        e.previewMeta = mkMeta({
            {QStringLiteral("Command"), app.execRaw},
            {QStringLiteral("Desktop ID"), app.id},
        });
        e.score = sc + qMin(app.launchCount * 8, 80);
        appMatches.append(e);
    }
    std::sort(appMatches.begin(), appMatches.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });

    QList<LauncherEntry> cmdMatches;
    for (const auto& c : kBuiltins) {
        const int sc = fuzzyScore(q, QLatin1String(c.title), QLatin1String(c.sub));
        if (sc < 0) continue;
        LauncherEntry e;
        e.kind = QStringLiteral("command");
        e.id = QLatin1String(c.id);
        e.title = QLatin1String(c.title);
        e.subtitle = QLatin1String(c.sub);
        e.iconId = QLatin1String(c.icon);
        e.section = QLatin1String(c.section);
        e.badge = QLatin1String(c.badge);
        e.actionHint = QLatin1String(c.hint);
        e.payload = QLatin1String(c.id);
        e.score = sc;
        cmdMatches.append(e);
    }
    std::sort(cmdMatches.begin(), cmdMatches.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });

    QList<LauncherEntry> winMatches;
    for (const auto& w : WindowManager::listOpenWindows(launcherWinId_)) {
        const int sc = fuzzyScore(q, w.title, w.appName);
        if (sc < 0) continue;
        LauncherEntry e;
        e.kind = QStringLiteral("window");
        e.title = w.title;
        e.subtitle = QStringLiteral("%1 · %2").arg(w.appName, w.monitorLabel);
        e.iconId = w.iconId;
        e.section = QStringLiteral("Open Windows");
        e.badge = QStringLiteral("Window");
        e.actionHint = QStringLiteral("Focus");
        e.winId = w.winId;
        e.payload = w.wmClass;
        e.score = sc - 40;
        winMatches.append(e);
    }
    std::sort(winMatches.begin(), winMatches.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });

    QList<LauncherEntry> projMatches;
    for (const auto& p : projectScanner_.projects()) {
        const int sc = fuzzyScore(q, p.name, p.shortPath);
        if (sc < 0) continue;
        LauncherEntry e;
        e.kind = QStringLiteral("project");
        e.title = p.name;
        e.subtitle = p.shortPath;
        e.iconId = QStringLiteral("builtin:workspace");
        e.section = QStringLiteral("Workspaces & Repos");
        e.badge = p.kind;
        e.actionHint = QStringLiteral("Open");
        e.payload = p.path;
        e.extra = defaultProjectEditor_;
        e.previewTitle = p.name;
        e.previewBody = p.shortPath;
        e.score = sc - 60;
        projMatches.append(e);
    }
    std::sort(projMatches.begin(), projMatches.end(), [](const LauncherEntry& a, const LauncherEntry& b) { return a.score > b.score; });

    // Combine cleanly by top-ranked group + fallback web search
    for (int i = 0; i < qMin(5, appMatches.size()); ++i) items.append(appMatches.at(i));
    for (int i = 0; i < qMin(4, cmdMatches.size()); ++i) items.append(cmdMatches.at(i));
    for (int i = 0; i < qMin(3, winMatches.size()); ++i) items.append(winMatches.at(i));
    for (int i = 0; i < qMin(4, projMatches.size()); ++i) items.append(projMatches.at(i));

    // Quick Web Search triggers (`g `, `gh `, `so `, or fallback at end)
    QString webUrl, webName, webQuery = q;
    if (q.startsWith(QStringLiteral("g "), Qt::CaseInsensitive)) {
        webQuery = q.mid(2).trimmed();
        webName = QStringLiteral("Search Google for \"%1\"").arg(webQuery);
        webUrl = QStringLiteral("https://www.google.com/search?q=") + QString::fromUtf8(QUrl::toPercentEncoding(webQuery));
    } else if (q.startsWith(QStringLiteral("gh "), Qt::CaseInsensitive)) {
        webQuery = q.mid(3).trimmed();
        webName = QStringLiteral("Search GitHub for \"%1\"").arg(webQuery);
        webUrl = QStringLiteral("https://github.com/search?q=") + QString::fromUtf8(QUrl::toPercentEncoding(webQuery));
    } else if (q.startsWith(QStringLiteral("so "), Qt::CaseInsensitive)) {
        webQuery = q.mid(3).trimmed();
        webName = QStringLiteral("Search StackOverflow for \"%1\"").arg(webQuery);
        webUrl = QStringLiteral("https://stackoverflow.com/search?q=") + QString::fromUtf8(QUrl::toPercentEncoding(webQuery));
    } else if (items.size() < 4 && !calc_.valid) {
        webName = QStringLiteral("Search Google for \"%1\"").arg(q);
        webUrl = QStringLiteral("https://www.google.com/search?q=") + QString::fromUtf8(QUrl::toPercentEncoding(q));
    }
    if (!webUrl.isEmpty()) {
        LauncherEntry we;
        we.kind = QStringLiteral("web");
        we.title = webName;
        we.subtitle = webUrl;
        we.iconId = QStringLiteral("builtin:link");
        we.section = QStringLiteral("Web Search");
        we.badge = QStringLiteral("Quicklink");
        we.actionHint = QStringLiteral("Search");
        we.payload = webUrl;
        items.append(we);
    }

    resultsModel_.setEntries(items);
    selectAfterRebuild(items.size());
}

void LauncherController::rebuildActions() {
    QList<ActionItem> actions;
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    if (!e) {
        actionsModel_.setActions(actions);
        return;
    }

    if (e->kind == QStringLiteral("app")) {
        actions.append({QStringLiteral("default"), QStringLiteral("Open Application"), QStringLiteral("↵"), e->iconId, false});
        actions.append({QStringLiteral("copy_exec"), QStringLiteral("Copy Launch Command"), QStringLiteral("Ctrl+C"), QStringLiteral("builtin:clipboard"), false});
        actions.append({QStringLiteral("reveal_desktop"), QStringLiteral("Open .desktop Folder"), QString(), QStringLiteral("builtin:folder"), false});
    } else if (e->kind == QStringLiteral("project")) {
        for (const auto& ed : editors_) {
            actions.append({QStringLiteral("open_ed:") + ed.id, QStringLiteral("Open in %1").arg(ed.label), QString(), ed.iconId, false});
        }
        actions.append({QStringLiteral("open_term"), QStringLiteral("Open in Terminal"), QString(), QStringLiteral("builtin:terminal"), false});
        actions.append({QStringLiteral("reveal"), QStringLiteral("Show in File Manager"), QString(), QStringLiteral("builtin:folder"), false});
        actions.append({QStringLiteral("copy_payload"), QStringLiteral("Copy Path"), QStringLiteral("Ctrl+C"), QStringLiteral("builtin:clipboard"), false});
    } else if (e->kind == QStringLiteral("window")) {
        actions.append({QStringLiteral("default"), QStringLiteral("Focus Window"), QStringLiteral("↵"), QStringLiteral("builtin:window"), false});
        actions.append({QStringLiteral("wtile:left"), QStringLiteral("Tile Left Half"), QString(), QStringLiteral("builtin:window"), false});
        actions.append({QStringLiteral("wtile:right"), QStringLiteral("Tile Right Half"), QString(), QStringLiteral("builtin:window"), false});
        actions.append({QStringLiteral("wtile:max"), QStringLiteral("Maximize Window"), QString(), QStringLiteral("builtin:window"), false});
        actions.append({QStringLiteral("wtile:nextmon"), QStringLiteral("Move to Other Monitor"), QString(), QStringLiteral("builtin:window"), false});
        actions.append({QStringLiteral("wclose"), QStringLiteral("Close Window"), QString(), QStringLiteral("builtin:power"), true});
    } else if (e->kind == QStringLiteral("clipboard")) {
        actions.append({QStringLiteral("default"), QStringLiteral("Paste to Active App"), QStringLiteral("↵"), QStringLiteral("builtin:clipboard"), false});
        actions.append({QStringLiteral("cb_copy"), QStringLiteral("Copy to Clipboard Only"), QStringLiteral("Ctrl+C"), QStringLiteral("builtin:clipboard"), false});
        actions.append({QStringLiteral("cb_delete"), QStringLiteral("Delete Entry"), QStringLiteral("Del"), QStringLiteral("builtin:power"), true});
        actions.append({QStringLiteral("cb_clear"), QStringLiteral("Clear All History"), QString(), QStringLiteral("builtin:power"), true});
    } else if (e->kind == QStringLiteral("calc")) {
        actions.append({QStringLiteral("default"), QStringLiteral("Copy Result"), QStringLiteral("↵"), QStringLiteral("builtin:calc"), false});
        actions.append({QStringLiteral("calc_copy_full"), QStringLiteral("Copy Full Equation"), QString(), QStringLiteral("builtin:clipboard"), false});
    } else if (e->kind == QStringLiteral("file")) {
        actions.append({QStringLiteral("default"), QStringLiteral("Open File / Folder"), QStringLiteral("↵"), e->iconId, false});
        actions.append({QStringLiteral("reveal"), QStringLiteral("Reveal Containing Folder"), QString(), QStringLiteral("builtin:folder"), false});
        actions.append({QStringLiteral("copy_payload"), QStringLiteral("Copy Path"), QStringLiteral("Ctrl+C"), QStringLiteral("builtin:clipboard"), false});
    } else {
        actions.append({QStringLiteral("default"), e->actionHint.isEmpty() ? QStringLiteral("Run") : e->actionHint, QStringLiteral("↵"), e->iconId, false});
    }

    actionsModel_.setActions(actions);
}

void LauncherController::activateCurrent() {
    if (actionsOpen_) {
        executeActionIndex(actionSelectedIndex_);
        return;
    }
    activateIndex(selectedIndex_);
}

void LauncherController::openActionsForSelected() {
    if (selectedIndex_ < 0 || selectedIndex_ >= resultsModel_.rowCount()) return;
    setActionsOpen(!actionsOpen_);
}

void LauncherController::activateIndex(int row) {
    const auto* e = resultsModel_.entryAt(row);
    if (!e) return;

    if (e->kind == QStringLiteral("calc")) {
        clipboard_.copyText(e->payload);
        showToast(QStringLiteral("Copied: %1").arg(e->payload));
        hideLauncher();
        return;
    }

    if (e->kind == QStringLiteral("app")) {
        for (const DesktopApp& app : appScanner_.apps()) {
            if (app.id == e->payload) {
                appScanner_.launch(app);
                showToast(QStringLiteral("Launched %1").arg(app.name));
                hideLauncher();
                return;
            }
        }
        return;
    }

    if (e->kind == QStringLiteral("window")) {
        const unsigned long targetId = e->winId;
        hideLauncher();
        WindowManager::focusWindow(targetId);
        return;
    }

    if (e->kind == QStringLiteral("clipboard")) {
        const int idx = e->intPayload;
        const unsigned long targetWin = lastActiveWinId_;
        hideLauncher();
        clipboard_.copyAndPasteIndex(idx, targetWin);
        return;
    }

    if (e->kind == QStringLiteral("project")) {
        for (const auto& ed : editors_) {
            if (ed.id == e->extra) {
                ProjectScanner::openInEditor(e->payload, ed);
                hideLauncher();
                return;
            }
        }
        if (!editors_.isEmpty()) {
            ProjectScanner::openInEditor(e->payload, editors_.first());
        } else {
            ProjectScanner::revealInFileManager(e->payload);
        }
        hideLauncher();
        return;
    }

    if (e->kind == QStringLiteral("file") || e->kind == QStringLiteral("web")) {
        EnvUtils::launchDetached(QStringLiteral("xdg-open"), {e->payload});
        hideLauncher();
        return;
    }

    if (e->kind == QStringLiteral("command")) {
        const QString cmd = e->payload;
        if (cmd == QStringLiteral("mode:clipboard")) { enterMode(QStringLiteral("clipboard")); return; }
        if (cmd == QStringLiteral("mode:windows")) { enterMode(QStringLiteral("windows")); return; }
        if (cmd == QStringLiteral("mode:files")) { enterMode(QStringLiteral("files")); return; }
        if (cmd.startsWith(QStringLiteral("mode:projects:"))) {
            defaultProjectEditor_ = cmd.section(':', 2);
            enterMode(QStringLiteral("projects"));
            return;
        }
        if (cmd == QStringLiteral("sys:prefs")) { setSettingsOpen(true); return; }
        if (cmd == QStringLiteral("sys:refresh")) { refreshAll(); return; }
        if (cmd == QStringLiteral("sys:terminal")) { ProjectScanner::openInTerminal(QDir::homePath()); hideLauncher(); return; }
        if (cmd == QStringLiteral("sys:lock")) { hideLauncher(); EnvUtils::launchDetached(QStringLiteral("xflock4")); return; }
        if (cmd == QStringLiteral("sys:trash")) {
            const QString trashDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash");
            QDir(trashDir + QStringLiteral("/files")).removeRecursively();
            QDir(trashDir + QStringLiteral("/info")).removeRecursively();
            QDir().mkpath(trashDir + QStringLiteral("/files"));
            QDir().mkpath(trashDir + QStringLiteral("/info"));
            showToast(QStringLiteral("Trash emptied"));
            return;
        }
        if (cmd.startsWith(QStringLiteral("win:"))) {
            const unsigned long target = lastActiveWinId_;
            hideLauncher();
            if (cmd == QStringLiteral("win:left")) WindowManager::applyTileAction(target, WindowTileAction::LeftHalf);
            else if (cmd == QStringLiteral("win:right")) WindowManager::applyTileAction(target, WindowTileAction::RightHalf);
            else if (cmd == QStringLiteral("win:max")) WindowManager::applyTileAction(target, WindowTileAction::Maximize);
            else if (cmd == QStringLiteral("win:center")) WindowManager::applyTileAction(target, WindowTileAction::Center);
            else if (cmd == QStringLiteral("win:nextmon")) WindowManager::applyTileAction(target, WindowTileAction::MoveNextMonitor);
            else if (cmd == QStringLiteral("win:min")) WindowManager::applyTileAction(target, WindowTileAction::Minimize);
            return;
        }
    }
}

void LauncherController::executeActionIndex(int row) {
    const auto* act = actionsModel_.actionAt(row);
    const auto* e = resultsModel_.entryAt(selectedIndex_);
    if (!act || !e) return;

    const QString aid = act->actionId;
    setActionsOpen(false);

    if (aid == QStringLiteral("default")) {
        activateIndex(selectedIndex_);
        return;
    }
    if (aid == QStringLiteral("copy_payload")) {
        clipboard_.copyText(e->payload);
        showToast(QStringLiteral("Copied path"));
        hideLauncher();
        return;
    }
    if (aid == QStringLiteral("calc_copy_full")) {
        clipboard_.copyText(QStringLiteral("%1 = %2").arg(e->extra, e->payload));
        showToast(QStringLiteral("Copied full equation"));
        hideLauncher();
        return;
    }
    if (aid == QStringLiteral("copy_exec")) {
        for (const DesktopApp& app : appScanner_.apps()) {
            if (app.id == e->payload) {
                clipboard_.copyText(app.execRaw);
                showToast(QStringLiteral("Copied command"));
                hideLauncher();
                return;
            }
        }
    }
    if (aid == QStringLiteral("reveal_desktop")) {
        for (const DesktopApp& app : appScanner_.apps()) {
            if (app.id == e->payload) {
                ProjectScanner::revealInFileManager(app.desktopFile);
                hideLauncher();
                return;
            }
        }
    }
    if (aid.startsWith(QStringLiteral("open_ed:"))) {
        const QString edId = aid.mid(8);
        for (const auto& ed : editors_) {
            if (ed.id == edId) {
                ProjectScanner::openInEditor(e->payload, ed);
                hideLauncher();
                return;
            }
        }
    }
    if (aid == QStringLiteral("open_term")) {
        ProjectScanner::openInTerminal(e->payload);
        hideLauncher();
        return;
    }
    if (aid == QStringLiteral("reveal")) {
        ProjectScanner::revealInFileManager(e->payload);
        hideLauncher();
        return;
    }
    if (aid.startsWith(QStringLiteral("wtile:"))) {
        const unsigned long target = e->winId;
        hideLauncher();
        if (aid == QStringLiteral("wtile:left")) WindowManager::applyTileAction(target, WindowTileAction::LeftHalf);
        else if (aid == QStringLiteral("wtile:right")) WindowManager::applyTileAction(target, WindowTileAction::RightHalf);
        else if (aid == QStringLiteral("wtile:max")) WindowManager::applyTileAction(target, WindowTileAction::Maximize);
        else if (aid == QStringLiteral("wtile:nextmon")) WindowManager::applyTileAction(target, WindowTileAction::MoveNextMonitor);
        return;
    }
    if (aid == QStringLiteral("wclose")) {
        WindowManager::closeWindow(e->winId);
        QTimer::singleShot(150, this, [this]() { rebuildResults(); });
        return;
    }
    if (aid == QStringLiteral("cb_copy")) {
        clipboard_.copyIndex(e->intPayload);
        showToast(QStringLiteral("Copied to clipboard"));
        hideLauncher();
        return;
    }
    if (aid == QStringLiteral("cb_delete")) {
        clipboard_.deleteIndex(e->intPayload);
        rebuildResults();
        return;
    }
    if (aid == QStringLiteral("cb_clear")) {
        clipboard_.clearAll();
        rebuildResults();
        return;
    }
}
