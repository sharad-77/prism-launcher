#include "x11_hotkey.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QRect>
#include <QStringList>
#include <xcb/xproto.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>

#ifdef KeyPress
#undef KeyPress
#endif
#ifdef KeyRelease
#undef KeyRelease
#endif
#ifdef FocusIn
#undef FocusIn
#endif
#ifdef FocusOut
#undef FocusOut
#endif
#ifdef None
#undef None
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef Status
#undef Status
#endif

namespace {

Display* x11Display() {
    auto* x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    return x11App ? x11App->display() : nullptr;
}

thread_local int g_grabErrorCode = 0;

int captureGrabError(Display*, XErrorEvent* ev) {
    if (ev && ev->error_code != 0) {
        g_grabErrorCode = ev->error_code;
    }
    return 0;
}

int ignoreX11Error(Display*, XErrorEvent*) {
    return 0;
}

class ScopedIgnoreXErrors {
public:
    explicit ScopedIgnoreXErrors(Display* dpy) : dpy_(dpy) {
        if (dpy_) prev_ = XSetErrorHandler(ignoreX11Error);
    }
    ~ScopedIgnoreXErrors() {
        if (dpy_) {
            XSync(dpy_, False);
            XSetErrorHandler(prev_);
        }
    }

private:
    Display* dpy_ = nullptr;
    XErrorHandler prev_ = nullptr;
};

bool isWaylandSession() {
    return qEnvironmentVariable("XDG_SESSION_TYPE").compare(QStringLiteral("wayland"), Qt::CaseInsensitive) == 0 ||
           !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
}

}  // namespace

X11HotkeyManager::X11HotkeyManager(QObject* parent) : QObject(parent) {
    qGuiApp->installNativeEventFilter(this);
    initXInputMonitor();
}

X11HotkeyManager::~X11HotkeyManager() {
    endFocusSession();
    unregisterHotkey();
    if (xiNotifier_) {
        xiNotifier_->setEnabled(false);
    }
    if (xiDisplay_) {
        XCloseDisplay(xiDisplay_);
        xiDisplay_ = nullptr;
    }
    qGuiApp->removeNativeEventFilter(this);
}

bool X11HotkeyManager::parseShortcut(const QString& shortcut, uint32_t& keySym, uint32_t& mods) {
    mods = 0;
    keySym = 0;

    QString normalized = shortcut;
    normalized.replace(QStringLiteral("<Alt>"), QStringLiteral("Alt+"), Qt::CaseInsensitive);
    normalized.replace(QStringLiteral("<Control>"), QStringLiteral("Ctrl+"), Qt::CaseInsensitive);
    normalized.replace(QStringLiteral("<Primary>"), QStringLiteral("Ctrl+"), Qt::CaseInsensitive);
    normalized.replace(QStringLiteral("<Ctrl>"), QStringLiteral("Ctrl+"), Qt::CaseInsensitive);
    normalized.replace(QStringLiteral("<Shift>"), QStringLiteral("Shift+"), Qt::CaseInsensitive);
    normalized.replace(QStringLiteral("<Super>"), QStringLiteral("Super+"), Qt::CaseInsensitive);

    const QStringList parts = normalized.split('+', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;

    for (int i = 0; i < parts.size(); ++i) {
        const QString token = parts.at(i).trimmed();
        const QString low = token.toLower();
        if (i < parts.size() - 1) {
            if (low == QStringLiteral("alt")) mods |= Mod1Mask;
            else if (low == QStringLiteral("ctrl") || low == QStringLiteral("control") || low == QStringLiteral("primary")) mods |= ControlMask;
            else if (low == QStringLiteral("shift")) mods |= ShiftMask;
            else if (low == QStringLiteral("super") || low == QStringLiteral("meta") || low == QStringLiteral("win")) mods |= Mod4Mask;
        } else {
            QByteArray symName;
            if (low == QStringLiteral("space")) symName = "space";
            else if (low == QStringLiteral("return") || low == QStringLiteral("enter")) symName = "Return";
            else if (low == QStringLiteral("tab")) symName = "Tab";
            else if (low == QStringLiteral("slash")) symName = "slash";
            else symName = token.toUtf8();

            KeySym ks = XStringToKeysym(symName.constData());
            if (ks == 0L && token.size() == 1) {
                ks = static_cast<KeySym>(token.at(0).toLower().unicode());
            }
            if (ks == 0L) return false;
            keySym = static_cast<uint32_t>(ks);
        }
    }
    return keySym != 0;
}

bool X11HotkeyManager::registerHotkey(const QString& shortcut) {
    unregisterHotkey();
    lastError_.clear();
    hotkeyWarning_.clear();

    Display* dpy = x11Display();
    if (!dpy) {
        lastError_ = QStringLiteral("Global shortcut unavailable: no active X11 display connection.");
        hotkeyWarning_ = lastError_;
        return false;
    }

    uint32_t keySym = 0;
    uint32_t mods = 0;
    if (!parseShortcut(shortcut, keySym, mods)) {
        lastError_ = QStringLiteral("Invalid shortcut format: %1").arg(shortcut);
        hotkeyWarning_ = lastError_;
        return false;
    }

    const KeyCode kc = XKeysymToKeycode(dpy, static_cast<KeySym>(keySym));
    if (kc == 0) {
        lastError_ = QStringLiteral("Could not map key in shortcut: %1").arg(shortcut);
        hotkeyWarning_ = lastError_;
        return false;
    }

    const Window root = DefaultRootWindow(dpy);
    // Grab across NumLock (Mod2Mask) and CapsLock (LockMask) combinations while detecting BadAccess
    XSync(dpy, False);
    g_grabErrorCode = 0;
    XErrorHandler prevHandler = XSetErrorHandler(captureGrabError);

    const uint32_t lockMasks[] = {0, LockMask, Mod2Mask, LockMask | Mod2Mask};
    for (uint32_t extra : lockMasks) {
        XGrabKey(dpy, kc, mods | extra, root, False, GrabModeAsync, GrabModeAsync);
    }
    XSync(dpy, False);
    XSetErrorHandler(prevHandler);

    if (g_grabErrorCode == BadAccess) {
        for (uint32_t extra : lockMasks) {
            XUngrabKey(dpy, static_cast<int>(kc), mods | extra, root);
        }
        XSync(dpy, False);
        lastError_ = QStringLiteral(
            "%1 is already reserved by your window manager or another launcher (e.g. XFCE/GNOME Window Menu, KRunner, or Ulauncher). "
            "Free %1 in desktop Keyboard/Window Manager shortcuts or set a different hotkey.")
                         .arg(shortcut);
        hotkeyWarning_ = lastError_;
        return false;
    }
    if (g_grabErrorCode != 0) {
        for (uint32_t extra : lockMasks) {
            XUngrabKey(dpy, static_cast<int>(kc), mods | extra, root);
        }
        XSync(dpy, False);
        lastError_ = QStringLiteral("Failed to register X11 global hotkey %1 (error %2).").arg(shortcut).arg(g_grabErrorCode);
        hotkeyWarning_ = lastError_;
        return false;
    }

    grabbedKeycode_ = kc;
    grabbedMods_ = mods;
    isGrabbed_ = true;

    if (isWaylandSession()) {
        hotkeyWarning_ = QStringLiteral(
            "Wayland session detected: XWayland hotkeys cannot trigger over native Wayland apps. "
            "Bind %1 to 'prism-launcher --toggle' (or your AppImage --toggle) in desktop Keyboard Shortcuts.")
                             .arg(shortcut);
    }
    return true;
}

void X11HotkeyManager::unregisterHotkey() {
    if (!isGrabbed_) return;
    Display* dpy = x11Display();
    if (dpy) {
        const Window root = DefaultRootWindow(dpy);
        const uint32_t lockMasks[] = {0, LockMask, Mod2Mask, LockMask | Mod2Mask};
        for (uint32_t extra : lockMasks) {
            XUngrabKey(dpy, static_cast<int>(grabbedKeycode_), grabbedMods_ | extra, root);
        }
        XSync(dpy, False);
    }
    grabbedKeycode_ = 0;
    grabbedMods_ = 0;
    isGrabbed_ = false;
}

bool X11HotkeyManager::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) {
    Q_UNUSED(result);
    if (eventType != "xcb_generic_event_t") return false;

    auto* ev = static_cast<xcb_generic_event_t*>(message);
    const uint8_t type = ev->response_type & ~0x80;

    if (isGrabbed_ && type == XCB_KEY_PRESS) {
        auto* kp = reinterpret_cast<xcb_key_press_event_t*>(ev);
        // Ignore Lock/Mod2/Mod3/Mod5, mouse button masks, and XKB group bits (bits 13-14)
        constexpr uint32_t kTrackedMods =
            XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4;
        const uint32_t cleanState = kp->state & kTrackedMods;
        if (kp->detail == grabbedKeycode_ && cleanState == grabbedMods_) {
            // Guard against X11 key auto-repeat bounce if user holds Alt+Space briefly
            if (lastTriggerTime_ != 0 && static_cast<uint32_t>(kp->time - lastTriggerTime_) < 160) {
                return true;
            }
            lastTriggerTime_ = kp->time;
            currentEventTimestamp_ = kp->time;
            emit hotkeyTriggered();
            currentEventTimestamp_ = 0;
            return true;
        }
        return false;
    }

    if (sessionActive_ && !suspendFocusGuard_ && trackedWinId_ && type == XCB_FOCUS_OUT) {
        auto* fo = reinterpret_cast<xcb_focus_out_event_t*>(ev);
        if (fo->event != static_cast<xcb_window_t>(trackedWinId_)) {
            return false;
        }
        if (fo->mode != XCB_NOTIFY_MODE_NORMAL) {
            // Explicit keyboard grab by WM (Alt+Tab switcher, screenshot tool, lock screen, menu).
            lastFocusOutAllowHide_ = true;
            return false;
        }

        processXInputEvents();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if ((lastOutsideClickMs_ > 0 && now - lastOutsideClickMs_ <= 500) ||
            (lastWmSwitchMs_ > 0 && now - lastWmSwitchMs_ <= 1200)) {
            lastFocusOutAllowHide_ = true;
            return false;
        }

        Display* dpy = x11Display();
        if (!dpy) {
            lastFocusOutAllowHide_ = true;
            return false;
        }

        Window curFocus = 0L;
        int revert = RevertToParent;
        unsigned int pointerMask = 0;
        {
            ScopedIgnoreXErrors errGuard(dpy);
            XGetInputFocus(dpy, &curFocus, &revert);
            Window rRet = 0L, cRet = 0L;
            int rx = 0, ry = 0, wx = 0, wy = 0;
            XQueryPointer(dpy, DefaultRootWindow(dpy), &rRet, &cRet, &rx, &ry, &wx, &wy, &pointerMask);
        }
        if ((pointerMask & (Button1Mask | Button2Mask | Button3Mask)) != 0) {
            lastFocusOutAllowHide_ = true;
            return false;
        }

        const unsigned long activeWin = activeWindowId();
        const bool focusIsKnownBg = isKnownBackgroundWindow(static_cast<unsigned long>(curFocus));
        const bool activeIsKnownBg =
            (activeWin == 0 || activeWin == trackedWinId_ || isKnownBackgroundWindow(activeWin));

        if (focusIsKnownBg && activeIsKnownBg && allowFocusReclaimNow()) {
            // Sloppy focus / click_to_focus=false or WM bounce shifted focus to a pre-existing
            // background window without any user click or Alt+Tab/Super switch. Reclaim immediately.
            lastFocusOutAllowHide_ = false;
            forceInputFocus(trackedWinId_);
            emit reclaimFocusRequested();
        } else {
            lastFocusOutAllowHide_ = true;
        }
    }
    return false;
}

void X11HotkeyManager::initXInputMonitor() {
    if (!x11Display()) return;
    xiDisplay_ = XOpenDisplay(nullptr);
    if (!xiDisplay_) return;

    int eventBase = 0, errorBase = 0;
    if (!XQueryExtension(xiDisplay_, "XInputExtension", &xiOpcode_, &eventBase, &errorBase)) {
        xiOpcode_ = -1;
        XCloseDisplay(xiDisplay_);
        xiDisplay_ = nullptr;
        return;
    }
    int major = 2, minor = 0;
    if (XIQueryVersion(xiDisplay_, &major, &minor) != Success || major < 2) {
        xiOpcode_ = -1;
        XCloseDisplay(xiDisplay_);
        xiDisplay_ = nullptr;
        return;
    }

    xiNotifier_ = new QSocketNotifier(ConnectionNumber(xiDisplay_), QSocketNotifier::Read, this);
    connect(xiNotifier_, &QSocketNotifier::activated, this, &X11HotkeyManager::processXInputEvents);
}

void X11HotkeyManager::updateXInputRootMask(bool enabled) {
    if (!xiDisplay_ || xiOpcode_ < 0 || xiMaskActive_ == enabled) return;

    XIEventMask evMask{};
    unsigned char maskData[XIMaskLen(XI_LASTEVENT)] = {};
    evMask.deviceid = XIAllMasterDevices;
    evMask.mask_len = sizeof(maskData);
    evMask.mask = maskData;

    if (enabled) {
        XISetMask(maskData, XI_RawButtonPress);
        XISetMask(maskData, XI_RawKeyPress);
    }

    {
        ScopedIgnoreXErrors errGuard(xiDisplay_);
        XISelectEvents(xiDisplay_, DefaultRootWindow(xiDisplay_), &evMask, 1);
        XSync(xiDisplay_, False);
        XEvent discard;
        while (XPending(xiDisplay_) > 0) {
            XNextEvent(xiDisplay_, &discard);
        }
    }
    xiMaskActive_ = enabled;
}

void X11HotkeyManager::processXInputEvents() {
    if (!xiDisplay_ || xiOpcode_ < 0) return;

    while (XPending(xiDisplay_) > 0) {
        if (!sessionActive_) break;
        XEvent ev;
        XNextEvent(xiDisplay_, &ev);
        if (ev.type != GenericEvent || ev.xcookie.extension != xiOpcode_) {
            continue;
        }
        if (!XGetEventData(xiDisplay_, &ev.xcookie)) {
            continue;
        }

        const int evType = ev.xcookie.evtype;
        const auto* raw = static_cast<const XIRawEvent*>(ev.xcookie.data);

        if (sessionActive_ && !suspendFocusGuard_ && evType == XI_RawButtonPress) {
            // Left/Middle/Right mouse button presses only (ignore wheel buttons 4..7).
            if (raw->detail >= 1 && raw->detail <= 3) {
                Window rRet = 0L, cRet = 0L;
                int rootX = 0, rootY = 0, winX = 0, winY = 0;
                unsigned int maskRet = 0;
                bool ptrOk = false;
                {
                    ScopedIgnoreXErrors errGuard(xiDisplay_);
                    ptrOk = (XQueryPointer(xiDisplay_, DefaultRootWindow(xiDisplay_),
                                           &rRet, &cRet, &rootX, &rootY, &winX, &winY, &maskRet) != 0);
                }
                if (ptrOk && !isPointInsideCard(rootX, rootY)) {
                    lastOutsideClickMs_ = QDateTime::currentMSecsSinceEpoch();
                    lastFocusOutAllowHide_ = true;
                    XFreeEventData(xiDisplay_, &ev.xcookie);
                    emit outsideClickDetected();
                    continue;
                }
            }
        } else if (sessionActive_ && !suspendFocusGuard_ && evType == XI_RawKeyPress) {
            XkbStateRec xkbState{};
            KeySym sym = 0L;
            unsigned int mods = 0;
            {
                ScopedIgnoreXErrors errGuard(xiDisplay_);
                XkbGetState(xiDisplay_, XkbUseCoreKbd, &xkbState);
                mods = xkbState.mods & (Mod1Mask | ControlMask | ShiftMask | Mod4Mask);
                sym = XkbKeycodeToKeysym(xiDisplay_, static_cast<KeyCode>(raw->detail), 0, 0);
            }
            const bool isOwnHotkey =
                isGrabbed_ && (static_cast<uint32_t>(raw->detail) == grabbedKeycode_) &&
                ((mods & (Mod1Mask | ControlMask | ShiftMask | Mod4Mask)) == grabbedMods_);

            const bool isWmSwitch = !isOwnHotkey && (
                sym == XK_Super_L || sym == XK_Super_R || sym == XK_Meta_L || sym == XK_Meta_R ||
                sym == XK_Menu ||
                ((mods & Mod4Mask) != 0) ||
                (((mods & Mod1Mask) != 0) &&
                 (sym == XK_Tab || sym == XK_ISO_Left_Tab || sym == XK_F4 || sym == XK_grave)) ||
                ((mods & (ControlMask | Mod1Mask)) == (ControlMask | Mod1Mask)));
            if (isWmSwitch) {
                lastWmSwitchMs_ = QDateTime::currentMSecsSinceEpoch();
                lastFocusOutAllowHide_ = true;
            }
        }

        XFreeEventData(xiDisplay_, &ev.xcookie);
    }
}

void X11HotkeyManager::snapshotOpenWindows() {
    openWindowIds_.clear();
    Display* dpy = x11Display();
    if (!dpy) return;

    ScopedIgnoreXErrors errGuard(dpy);
    const Window root = DefaultRootWindow(dpy);
    openWindowIds_.insert(static_cast<unsigned long>(root));

    Window rootRet = 0L, parentRet = 0L;
    Window* children = nullptr;
    unsigned int nChildren = 0;
    if (XQueryTree(dpy, root, &rootRet, &parentRet, &children, &nChildren) && children) {
        for (unsigned int i = 0; i < nChildren; ++i) {
            openWindowIds_.insert(static_cast<unsigned long>(children[i]));
        }
        XFree(children);
    }

    const Atom clientAtom = XInternAtom(dpy, "_NET_CLIENT_LIST", False);
    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(dpy, root, clientAtom, 0, 4096, False, XA_WINDOW,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &data) == Success && data) {
        auto* wins = reinterpret_cast<unsigned long*>(data);
        for (unsigned long i = 0; i < nitems; ++i) {
            openWindowIds_.insert(wins[i]);
        }
        XFree(data);
    }
}

bool X11HotkeyManager::isKnownBackgroundWindow(unsigned long winId) const {
    if (winId == 0UL || winId == static_cast<unsigned long>(PointerRoot) || winId == trackedWinId_) {
        return true;
    }
    if (openWindowIds_.contains(winId)) return true;

    Display* dpy = x11Display();
    if (!dpy) return false;

    ScopedIgnoreXErrors errGuard(dpy);
    const Window root = DefaultRootWindow(dpy);
    Window cur = static_cast<Window>(winId);
    for (int depth = 0; depth < 32 && cur != 0L && cur != root; ++depth) {
        if (openWindowIds_.contains(static_cast<unsigned long>(cur))) return true;
        Window rootRet = 0L, parentRet = 0L;
        Window* children = nullptr;
        unsigned int nChildren = 0;
        if (!XQueryTree(dpy, cur, &rootRet, &parentRet, &children, &nChildren)) {
            break;
        }
        if (children) XFree(children);
        if (parentRet == 0L || parentRet == root) {
            return openWindowIds_.contains(static_cast<unsigned long>(cur));
        }
        cur = parentRet;
    }
    return false;
}

bool X11HotkeyManager::isPointInsideCard(int rootX, int rootY) const {
    if (!xiDisplay_ || !trackedWinId_) return true;

    ScopedIgnoreXErrors errGuard(xiDisplay_);
    XWindowAttributes attrs{};
    if (!XGetWindowAttributes(xiDisplay_, static_cast<Window>(trackedWinId_), &attrs) ||
        attrs.map_state != IsViewable) {
        return false;
    }
    int winRootX = 0, winRootY = 0;
    Window childRet = 0L;
    if (!XTranslateCoordinates(xiDisplay_, static_cast<Window>(trackedWinId_),
                               DefaultRootWindow(xiDisplay_), 0, 0, &winRootX, &winRootY, &childRet)) {
        return false;
    }
    const qreal dpr = trackedWindow_ ? trackedWindow_->devicePixelRatio() : 1.0;
    const int marginPx = qRound(shadowMargin_ * dpr);
    const QRect cardRect = QRect(winRootX, winRootY, attrs.width, attrs.height)
                               .adjusted(marginPx, marginPx, -marginPx, -marginPx);
    return cardRect.contains(rootX, rootY);
}

bool X11HotkeyManager::allowFocusReclaimNow() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    while (!recentReclaimTimestampsMs_.isEmpty() && now - recentReclaimTimestampsMs_.first() > 500) {
        recentReclaimTimestampsMs_.removeFirst();
    }
    if (recentReclaimTimestampsMs_.size() >= 8) {
        return false;
    }
    recentReclaimTimestampsMs_.append(now);
    return true;
}

void X11HotkeyManager::beginFocusSession(QWindow* window, int shadowMargin) {
    trackedWindow_ = window;
    trackedWinId_ = window ? static_cast<unsigned long>(window->winId()) : 0UL;
    shadowMargin_ = shadowMargin;
    lastOutsideClickMs_ = 0;
    lastWmSwitchMs_ = 0;
    lastFocusOutAllowHide_ = false;
    recentReclaimTimestampsMs_.clear();
    snapshotOpenWindows();
    sessionActive_ = (trackedWinId_ != 0UL);
    updateXInputRootMask(sessionActive_ && !suspendFocusGuard_);
}

void X11HotkeyManager::endFocusSession() {
    sessionActive_ = false;
    updateXInputRootMask(false);
    openWindowIds_.clear();
    recentReclaimTimestampsMs_.clear();
    lastFocusOutAllowHide_ = true;
}

void X11HotkeyManager::setSuspendFocusGuard(bool suspended) {
    if (suspendFocusGuard_ == suspended) return;
    suspendFocusGuard_ = suspended;
    if (!suspendFocusGuard_ && sessionActive_) {
        lastOutsideClickMs_ = 0;
        lastWmSwitchMs_ = 0;
        lastFocusOutAllowHide_ = false;
        snapshotOpenWindows();
    }
    updateXInputRootMask(sessionActive_ && !suspendFocusGuard_);
}

bool X11HotkeyManager::shouldHideOnFocusLoss() const {
    if (xiOpcode_ < 0 || !sessionActive_) return true;
    const_cast<X11HotkeyManager*>(this)->processXInputEvents();

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if ((lastOutsideClickMs_ > 0 && now - lastOutsideClickMs_ <= 500) ||
        (lastWmSwitchMs_ > 0 && now - lastWmSwitchMs_ <= 1200)) {
        return true;
    }
    if (lastFocusOutAllowHide_) return true;

    const unsigned long activeWin = activeWindowId();
    if (activeWin != 0 && activeWin != trackedWinId_ && !isKnownBackgroundWindow(activeWin)) {
        return true;
    }
    return false;
}

void X11HotkeyManager::forceInputFocus(unsigned long winId) {
    if (!winId) return;
    Display* dpy = x11Display();
    if (!dpy) return;
    ScopedIgnoreXErrors errGuard(dpy);
    XSetInputFocus(dpy, static_cast<Window>(winId), RevertToParent, CurrentTime);
    XFlush(dpy);
}

void X11HotkeyManager::configureFramelessShadowWindow(QWindow* window, int shadowMargin) {
    if (!window) return;
    Display* dpy = x11Display();
    if (!dpy) return;

    const Window win = static_cast<Window>(window->winId());
    if (!win) return;

    // Tell EWMH compositors (xfwm4, Mutter, KWin) that this window already renders
    // its own client-side shadow inside `shadowMargin` transparent border.
    const Atom frameExtents = XInternAtom(dpy, "_GTK_FRAME_EXTENTS", False);
    const unsigned long extents[4] = {
        static_cast<unsigned long>(shadowMargin),
        static_cast<unsigned long>(shadowMargin),
        static_cast<unsigned long>(shadowMargin),
        static_cast<unsigned long>(shadowMargin),
    };
    XChangeProperty(dpy, win, frameExtents, XA_CARDINAL, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(extents), 4);

    // Ensure Utility/Dialog window type + skip taskbar/pager so xfwm4 skips window-frame shadow
    const Atom winType = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    const Atom utilityType = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_UTILITY", False);
    XChangeProperty(dpy, win, winType, XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(&utilityType), 1);

    const Atom wmState = XInternAtom(dpy, "_NET_WM_STATE", False);
    const Atom atoms[3] = {
        XInternAtom(dpy, "_NET_WM_STATE_SKIP_TASKBAR", False),
        XInternAtom(dpy, "_NET_WM_STATE_SKIP_PAGER", False),
        XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False),
    };
    XChangeProperty(dpy, win, wmState, XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char*>(atoms), 3);
    XFlush(dpy);
}

unsigned long X11HotkeyManager::activeWindowId() {
    Display* dpy = x11Display();
    if (!dpy) return 0;

    const Atom activeAtom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0;
    unsigned long bytesAfter = 0;
    unsigned char* data = nullptr;

    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), activeAtom, 0, 1, False, XA_WINDOW,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &data) == Success && data) {
        unsigned long wid = 0;
        if (nitems > 0) wid = *reinterpret_cast<unsigned long*>(data);
        XFree(data);
        return wid;
    }
    return 0;
}

void X11HotkeyManager::activateWindowById(unsigned long winId, uint32_t timestamp) {
    if (!winId) return;
    Display* dpy = x11Display();
    if (!dpy) return;

    XEvent xev = {};
    xev.xclient.type = ClientMessage;
    xev.xclient.window = static_cast<Window>(winId);
    xev.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    xev.xclient.format = 32;
    xev.xclient.data.l[0] = 2;  // pager / launcher source
    xev.xclient.data.l[1] = timestamp ? static_cast<long>(timestamp) : CurrentTime;
    xev.xclient.data.l[2] = 0;

    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &xev);
    XMapRaised(dpy, static_cast<Window>(winId));
    XFlush(dpy);
}
