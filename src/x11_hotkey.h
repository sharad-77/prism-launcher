#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QString>
#include <QWindow>
#include <cstdint>

/**
 * Registers global X11 hotkeys cleanly via Qt's XCB native event filter
 * (ignoring CapsLock and NumLock masks) and configures client-side shadow hints
 * (`_GTK_FRAME_EXTENTS` + `_NET_WM_WINDOW_TYPE_UTILITY`) so XFCE/xfwm4 does not
 * paint a rectangular box shadow around our rounded translucent window.
 */
class X11HotkeyManager : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT

public:
    explicit X11HotkeyManager(QObject* parent = nullptr);
    ~X11HotkeyManager() override;

    bool registerHotkey(const QString& shortcut);
    void unregisterHotkey();

    bool isGrabbed() const { return isGrabbed_; }
    QString lastError() const { return lastError_; }
    QString hotkeyWarning() const { return hotkeyWarning_; }
    uint32_t currentEventTimestamp() const { return currentEventTimestamp_; }

    static void configureFramelessShadowWindow(QWindow* window, int shadowMargin = 24);
    static unsigned long activeWindowId();
    static void activateWindowById(unsigned long winId, uint32_t timestamp = 0);

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

signals:
    void hotkeyTriggered();

private:
    static bool parseShortcut(const QString& shortcut, uint32_t& keySym, uint32_t& mods);

    uint32_t grabbedKeycode_ = 0;
    uint32_t grabbedMods_ = 0;
    uint32_t lastTriggerTime_ = 0;
    uint32_t currentEventTimestamp_ = 0;
    bool isGrabbed_ = false;
    QString lastError_;
    QString hotkeyWarning_;
};
