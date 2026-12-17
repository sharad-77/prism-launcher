#pragma once

#include <QAbstractNativeEventFilter>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QWindow>
#include <cstdint>

struct _XDisplay;
typedef struct _XDisplay Display;

/**
 * Registers global X11 hotkeys cleanly via Qt's XCB native event filter
 * (ignoring CapsLock and NumLock masks), configures client-side shadow hints
 * (`_GTK_FRAME_EXTENTS` + `_NET_WM_WINDOW_TYPE_UTILITY`) so XFCE/xfwm4 does not
 * paint a rectangular box shadow around our rounded translucent window, and guards
 * launcher focus against X11 sloppy-focus (`click_to_focus = false`) while still
 * dismissing cleanly on genuine outside clicks, Alt+Tab/Super switches, or new popups.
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

    /**
     * Begin monitoring root-level XInput2 button/key events for an open launcher
     * window and snapshot currently mapped windows so sloppy-focus transitions can
     * be distinguished from brand-new popups or genuine clicks outside the card.
     */
    void beginFocusSession(QWindow* window, int shadowMargin = 24);
    void endFocusSession();
    void setSuspendFocusGuard(bool suspended);
    Q_INVOKABLE bool shouldHideOnFocusLoss() const;

    static void configureFramelessShadowWindow(QWindow* window, int shadowMargin = 24);
    static unsigned long activeWindowId();
    static void activateWindowById(unsigned long winId, uint32_t timestamp = 0);
    static void forceInputFocus(unsigned long winId);

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

signals:
    void hotkeyTriggered();
    void outsideClickDetected();
    void reclaimFocusRequested();

private:
    static bool parseShortcut(const QString& shortcut, uint32_t& keySym, uint32_t& mods);
    void initXInputMonitor();
    void updateXInputRootMask(bool enabled);
    void processXInputEvents();
    void snapshotOpenWindows();
    bool isKnownBackgroundWindow(unsigned long winId) const;
    bool isPointInsideCard(int rootX, int rootY) const;
    bool allowFocusReclaimNow();

    uint32_t grabbedKeycode_ = 0;
    uint32_t grabbedMods_ = 0;
    uint32_t lastTriggerTime_ = 0;
    uint32_t currentEventTimestamp_ = 0;
    bool isGrabbed_ = false;
    QString lastError_;
    QString hotkeyWarning_;

    // Focus-follows-mouse guard state (active only while launcher popup is shown)
    Display* xiDisplay_ = nullptr;
    QSocketNotifier* xiNotifier_ = nullptr;
    int xiOpcode_ = -1;
    bool xiMaskActive_ = false;
    bool sessionActive_ = false;
    bool suspendFocusGuard_ = false;
    QPointer<QWindow> trackedWindow_;
    unsigned long trackedWinId_ = 0;
    int shadowMargin_ = 24;
    qint64 lastOutsideClickMs_ = 0;
    qint64 lastWmSwitchMs_ = 0;
    bool lastFocusOutAllowHide_ = true;
    QSet<unsigned long> openWindowIds_;
    QList<qint64> recentReclaimTimestampsMs_;
};
