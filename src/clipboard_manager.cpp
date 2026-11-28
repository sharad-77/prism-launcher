#include "clipboard_manager.h"
#include "env_utils.h"
#include "x11_hotkey.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>

ClipboardManager::ClipboardManager(QObject* parent) : QObject(parent) {
    load();
    if (auto* cb = QGuiApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, &ClipboardManager::onClipboardChanged);
        // Capture current clipboard seed on startup if non-empty
        const QString initial = cb->text();
        if (!initial.trimmed().isEmpty()) {
            onClipboardChanged();
        }
    }
}

QString ClipboardManager::storagePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/prism-launcher");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/clipboard.json");
}

QString ClipboardManager::makePreview(const QString& text) {
    QString oneLine = text;
    oneLine.replace('\r', ' ').replace('\n', QStringLiteral(" ↵ "));
    oneLine = oneLine.simplified();
    if (oneLine.size() > 110) {
        return oneLine.left(107) + QStringLiteral("...");
    }
    return oneLine;
}

void ClipboardManager::onClipboardChanged() {
    if (ignoreNextChange_) {
        ignoreNextChange_ = false;
        return;
    }
    auto* cb = QGuiApplication::clipboard();
    if (!cb) return;

    const QString text = cb->text();
    if (text.trimmed().isEmpty()) return;

    if (!entries_.isEmpty() && entries_.first().text == text) return;

    for (int i = 0; i < entries_.size(); ++i) {
        if (entries_.at(i).text == text) {
            entries_.removeAt(i);
            break;
        }
    }

    ClipboardEntry entry;
    entry.text = text;
    entry.preview = makePreview(text);
    entry.timestampMs = QDateTime::currentMSecsSinceEpoch();
    entry.charCount = text.size();
    entry.lineCount = text.count('\n') + 1;

    entries_.prepend(entry);
    while (entries_.size() > kMaxEntries) {
        entries_.removeLast();
    }
    save();
    emit historyChanged();
}

void ClipboardManager::copyText(const QString& text) {
    if (auto* cb = QGuiApplication::clipboard()) {
        ignoreNextChange_ = true;
        cb->setText(text);
    }
}

void ClipboardManager::copyIndex(int index) {
    if (index < 0 || index >= entries_.size()) return;
    ClipboardEntry chosen = entries_.takeAt(index);
    chosen.timestampMs = QDateTime::currentMSecsSinceEpoch();
    entries_.prepend(chosen);
    save();
    copyText(chosen.text);
    emit historyChanged();
}

void ClipboardManager::copyAndPasteIndex(int index, unsigned long targetWindowId) {
    copyIndex(index);
    QTimer::singleShot(110, [targetWindowId]() {
        if (targetWindowId) {
            X11HotkeyManager::activateWindowById(targetWindowId);
        }
        const QString xdotool = QStandardPaths::findExecutable(QStringLiteral("xdotool"));
        if (!xdotool.isEmpty()) {
            QTimer::singleShot(60, [xdotool]() {
                EnvUtils::launchDetached(xdotool, {QStringLiteral("key"), QStringLiteral("--clearmodifiers"), QStringLiteral("ctrl+v")});
            });
        }
    });
}

void ClipboardManager::deleteIndex(int index) {
    if (index < 0 || index >= entries_.size()) return;
    entries_.removeAt(index);
    save();
    emit historyChanged();
}

void ClipboardManager::clearAll() {
    entries_.clear();
    save();
    emit historyChanged();
}

void ClipboardManager::load() {
    QFile f(storagePath());
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray()) return;
    for (const auto& val : doc.array()) {
        const QJsonObject obj = val.toObject();
        ClipboardEntry e;
        e.text = obj.value(QStringLiteral("text")).toString();
        if (e.text.trimmed().isEmpty()) continue;
        e.preview = makePreview(e.text);
        e.timestampMs = obj.value(QStringLiteral("ts")).toInteger();
        e.charCount = e.text.size();
        e.lineCount = e.text.count('\n') + 1;
        entries_.append(e);
    }
}

void ClipboardManager::save() const {
    QJsonArray arr;
    for (const ClipboardEntry& e : entries_) {
        QJsonObject obj;
        obj.insert(QStringLiteral("text"), e.text);
        obj.insert(QStringLiteral("ts"), e.timestampMs);
        arr.append(obj);
    }
    QFile f(storagePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }
}
