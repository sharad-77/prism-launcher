#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

struct ClipboardEntry {
    QString text;
    QString preview;
    qint64 timestampMs = 0;
    int lineCount = 1;
    int charCount = 0;
};

class ClipboardManager : public QObject {
    Q_OBJECT

public:
    explicit ClipboardManager(QObject* parent = nullptr);

    const QList<ClipboardEntry>& entries() const { return entries_; }

    void copyIndex(int index);
    void copyAndPasteIndex(int index, unsigned long targetWindowId = 0);
    void copyText(const QString& text);
    void deleteIndex(int index);
    void clearAll();

signals:
    void historyChanged();

private slots:
    void onClipboardChanged();

private:
    void load();
    void save() const;
    static QString storagePath();
    static QString makePreview(const QString& text);

    QList<ClipboardEntry> entries_;
    bool ignoreNextChange_ = false;
    static constexpr int kMaxEntries = 100;
};
