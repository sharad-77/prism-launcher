#include "x11_hotkey.h"

#include <QGuiApplication>
#include <QStringList>
#include <xcb/xproto.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

#ifdef KeyPress
#undef KeyPress
#endif
#ifdef KeyRelease
#undef KeyRelease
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

bool isWaylandSession() {
    return qEnvironmentVariable("XDG_SESSION_TYPE").compare(QStringLiteral("wayland"), Qt::CaseInsensitive) == 0 ||
           !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
}

}  // namespace

X11HotkeyManager::X11HotkeyManager(QObject* parent) : QObject(parent) {
    qGuiApp->installNativeEventFilter(this);
}

X11HotkeyManager::~X11HotkeyManager() {
    unregisterHotkey();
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
    if (!isGrabbed_ || eventType != "xcb_generic_event_t") return false;

    auto* ev = static_cast<xcb_generic_event_t*>(message);
    const uint8_t type = ev->response_type & ~0x80;
    if (type != XCB_KEY_PRESS) return false;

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
