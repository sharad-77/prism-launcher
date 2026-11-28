#include "window_manager.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <algorithm>

#ifdef None
#undef None
#endif
#ifdef Bool
#undef Bool
#endif

namespace {

Display* getX11Display() {
    auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    return x11 ? x11->display() : nullptr;
}

QString resolveWindowIcon(const QString& wmClass) {
    const QString low = wmClass.toLower();
    const QString home = QDir::homePath();
    struct IconRule { const char* needle; QString icon; };
    const IconRule rules[] = {
        {"t3code", QStringLiteral("file:") + home + QStringLiteral("/.local/share/icons/hicolor/256x256/apps/com.t3tools.T3Code.png")},
        {"code-oss", QStringLiteral("theme:code-oss")},
        {".code", QStringLiteral("theme:code")},
        {"cursor", QStringLiteral("theme:co.anysphere.cursor")},
        {"antigravity-ide", QStringLiteral("theme:antigravity-ide")},
        {"antigravity", QStringLiteral("theme:antigravity")},
        {"google-chrome", QStringLiteral("theme:google-chrome")},
        {"brave-browser", QStringLiteral("theme:brave-browser")},
        {"mattermost", QStringLiteral("theme:mattermost-desktop")},
        {"wispr-flow", QStringLiteral("theme:wispr-flow")},
        {"clickup", QStringLiteral("theme:clickup-desktop")},
        {"workcomposer", QStringLiteral("file:/opt/workcomposer/icon.png")},
        {"xfce4-terminal", QStringLiteral("theme:utilities-terminal")},
    };
    for (const auto& rule : rules) {
        if (low.contains(QLatin1String(rule.needle))) {
            if (rule.icon.startsWith(QStringLiteral("file:"))) {
                if (QFileInfo::exists(rule.icon.mid(5))) return rule.icon;
            } else {
                return rule.icon;
            }
        }
    }
    const QString shortClass = wmClass.section('.', -1).toLower();
    if (!shortClass.isEmpty()) return QStringLiteral("theme:") + shortClass;
    return QStringLiteral("builtin:window");
}

QString getUtf8Property(Display* dpy, Window win, Atom prop) {
    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* data = nullptr;
    const Atom utf8Atom = XInternAtom(dpy, "UTF8_STRING", False);
    if (XGetWindowProperty(dpy, win, prop, 0, 1024, False, utf8Atom,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &data) == Success && data) {
        QString out = QString::fromUtf8(reinterpret_cast<const char*>(data), static_cast<int>(nitems));
        XFree(data);
        return out;
    }
    return {};
}

long getCardinalProperty(Display* dpy, Window win, Atom prop, long fallback = 0) {
    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* data = nullptr;
    if (XGetWindowProperty(dpy, win, prop, 0, 1, False, XA_CARDINAL,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &data) == Success && data) {
        long val = nitems > 0 ? *reinterpret_cast<long*>(data) : fallback;
        XFree(data);
        return val;
    }
    return fallback;
}

void setMaximized(Display* dpy, Window win, bool enable) {
    const Atom wmState = XInternAtom(dpy, "_NET_WM_STATE", False);
    const Atom maxH = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    const Atom maxV = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    XEvent xev = {};
    xev.xclient.type = ClientMessage;
    xev.xclient.window = win;
    xev.xclient.message_type = wmState;
    xev.xclient.format = 32;
    xev.xclient.data.l[0] = enable ? 1 : 0;  // _NET_WM_STATE_ADD : _NET_WM_STATE_REMOVE
    xev.xclient.data.l[1] = static_cast<long>(maxH);
    xev.xclient.data.l[2] = static_cast<long>(maxV);
    xev.xclient.data.l[3] = 2;
    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &xev);
}

QScreen* screenForPoint(const QPoint& pt) {
    const auto screens = QGuiApplication::screens();
    for (QScreen* s : screens) {
        if (s->geometry().contains(pt)) return s;
    }
    return QGuiApplication::primaryScreen();
}

}  // namespace

QList<X11WindowInfo> WindowManager::listOpenWindows(unsigned long excludeWinId) {
    QList<X11WindowInfo> out;
    Display* dpy = getX11Display();
    if (!dpy) return out;

    const Atom clientListAtom = XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", False);
    const Atom netWmNameAtom = XInternAtom(dpy, "_NET_WM_NAME", False);
    const Atom wmDesktopAtom = XInternAtom(dpy, "_NET_WM_DESKTOP", False);

    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* data = nullptr;

    if (XGetWindowProperty(dpy, DefaultRootWindow(dpy), clientListAtom, 0, 4096, False, XA_WINDOW,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &data) != Success || !data) {
        return out;
    }

    auto* windows = reinterpret_cast<Window*>(data);
    // Iterate in reverse stacking order (most recently focused first)
    for (long i = static_cast<long>(nitems) - 1; i >= 0; --i) {
        const Window w = windows[i];
        if (static_cast<unsigned long>(w) == excludeWinId) continue;

        XClassHint classHint = {nullptr, nullptr};
        QString wmClass;
        if (XGetClassHint(dpy, w, &classHint)) {
            wmClass = QString::fromUtf8(classHint.res_name ? classHint.res_name : "") + QLatin1Char('.') +
                      QString::fromUtf8(classHint.res_class ? classHint.res_class : "");
            if (classHint.res_name) XFree(classHint.res_name);
            if (classHint.res_class) XFree(classHint.res_class);
        }

        const QString lowClass = wmClass.toLower();
        if (lowClass.contains(QStringLiteral("xfdesktop")) ||
            lowClass.contains(QStringLiteral("xfce4-panel")) ||
            lowClass.contains(QStringLiteral("prism-launcher")) ||
            lowClass.contains(QStringLiteral("ulauncher"))) {
            continue;
        }

        QString title = getUtf8Property(dpy, w, netWmNameAtom);
        if (title.isEmpty()) {
            char* namePtr = nullptr;
            if (XFetchName(dpy, w, &namePtr) && namePtr) {
                title = QString::fromUtf8(namePtr);
                XFree(namePtr);
            }
        }
        if (title.isEmpty() || title == QStringLiteral("Desktop") || title == QStringLiteral("xfce4-panel")) {
            continue;
        }

        XWindowAttributes attrs = {};
        int absX = 0, absY = 0;
        Window child = 0L;
        if (XGetWindowAttributes(dpy, w, &attrs)) {
            XTranslateCoordinates(dpy, w, DefaultRootWindow(dpy), 0, 0, &absX, &absY, &child);
        }
        const QPoint center(absX + attrs.width / 2, absY + attrs.height / 2);
        QScreen* scr = screenForPoint(center);
        const QString monLabel = scr ? scr->name() : QStringLiteral("Screen");

        const long desk = getCardinalProperty(dpy, w, wmDesktopAtom, 0);

        X11WindowInfo info;
        info.winId = static_cast<unsigned long>(w);
        info.title = title;
        info.wmClass = wmClass;
        info.appName = wmClass.section('.', -1);
        info.iconId = resolveWindowIcon(wmClass);
        info.monitorLabel = monLabel;
        info.workspace = (desk == -1L || desk == 0xFFFFFFFFL) ? -1 : static_cast<int>(desk) + 1;
        out.append(info);
    }

    XFree(data);
    return out;
}

void WindowManager::focusWindow(unsigned long winId) {
    if (!winId) return;
    Display* dpy = getX11Display();
    if (!dpy) return;

    const Atom wmDesktopAtom = XInternAtom(dpy, "_NET_WM_DESKTOP", False);
    const Atom currentDeskAtom = XInternAtom(dpy, "_NET_CURRENT_DESKTOP", False);
    const long winDesk = getCardinalProperty(dpy, static_cast<Window>(winId), wmDesktopAtom, -1);
    const long curDesk = getCardinalProperty(dpy, DefaultRootWindow(dpy), currentDeskAtom, -1);
    if (winDesk >= 0 && curDesk >= 0 && winDesk != curDesk && winDesk != 0xFFFFFFFFL) {
        XEvent switchEv = {};
        switchEv.xclient.type = ClientMessage;
        switchEv.xclient.window = DefaultRootWindow(dpy);
        switchEv.xclient.message_type = currentDeskAtom;
        switchEv.xclient.format = 32;
        switchEv.xclient.data.l[0] = winDesk;
        switchEv.xclient.data.l[1] = CurrentTime;
        XSendEvent(dpy, DefaultRootWindow(dpy), False,
                   SubstructureRedirectMask | SubstructureNotifyMask, &switchEv);
    }

    XEvent xev = {};
    xev.xclient.type = ClientMessage;
    xev.xclient.window = static_cast<Window>(winId);
    xev.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    xev.xclient.format = 32;
    xev.xclient.data.l[0] = 2;
    xev.xclient.data.l[1] = CurrentTime;
    xev.xclient.data.l[2] = 0;

    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &xev);
    XMapRaised(dpy, static_cast<Window>(winId));
    XFlush(dpy);
}

void WindowManager::closeWindow(unsigned long winId) {
    if (!winId) return;
    Display* dpy = getX11Display();
    if (!dpy) return;

    XEvent xev = {};
    xev.xclient.type = ClientMessage;
    xev.xclient.window = static_cast<Window>(winId);
    xev.xclient.message_type = XInternAtom(dpy, "_NET_CLOSE_WINDOW", False);
    xev.xclient.format = 32;
    xev.xclient.data.l[0] = CurrentTime;
    xev.xclient.data.l[1] = 2;
    XSendEvent(dpy, DefaultRootWindow(dpy), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &xev);
    XFlush(dpy);
}

void WindowManager::applyTileAction(unsigned long winId, WindowTileAction action) {
    if (!winId) return;
    Display* dpy = getX11Display();
    if (!dpy) return;

    const Window w = static_cast<Window>(winId);
    XWindowAttributes attrs = {};
    int absX = 0, absY = 0;
    Window child = 0L;
    if (!XGetWindowAttributes(dpy, w, &attrs)) return;
    XTranslateCoordinates(dpy, w, DefaultRootWindow(dpy), 0, 0, &absX, &absY, &child);

    QScreen* curScreen = screenForPoint(QPoint(absX + attrs.width / 2, absY + attrs.height / 2));
    if (!curScreen) return;
    const QRect avail = curScreen->availableGeometry();

    focusWindow(winId);

    if (action == WindowTileAction::Minimize) {
        XIconifyWindow(dpy, w, DefaultScreen(dpy));
        XFlush(dpy);
        return;
    }

    if (action == WindowTileAction::Maximize) {
        setMaximized(dpy, w, true);
        XFlush(dpy);
        return;
    }

    setMaximized(dpy, w, false);

    QRect target = avail;
    if (action == WindowTileAction::LeftHalf) {
        target = QRect(avail.x(), avail.y(), avail.width() / 2, avail.height());
    } else if (action == WindowTileAction::RightHalf) {
        target = QRect(avail.x() + avail.width() / 2, avail.y(), avail.width() - avail.width() / 2, avail.height());
    } else if (action == WindowTileAction::TopHalf) {
        target = QRect(avail.x(), avail.y(), avail.width(), avail.height() / 2);
    } else if (action == WindowTileAction::BottomHalf) {
        target = QRect(avail.x(), avail.y() + avail.height() / 2, avail.width(), avail.height() - avail.height() / 2);
    } else if (action == WindowTileAction::Center) {
        const int cw = qRound(avail.width() * 0.72);
        const int ch = qRound(avail.height() * 0.78);
        target = QRect(avail.x() + (avail.width() - cw) / 2, avail.y() + (avail.height() - ch) / 2, cw, ch);
    } else if (action == WindowTileAction::MoveNextMonitor) {
        const auto screens = QGuiApplication::screens();
        if (screens.size() > 1) {
            const int curIdx = screens.indexOf(curScreen);
            QScreen* nextScreen = screens.at((curIdx + 1) % screens.size());
            const QRect nextAvail = nextScreen->availableGeometry();
            const int nw = qMin(attrs.width, nextAvail.width());
            const int nh = qMin(attrs.height, nextAvail.height());
            target = QRect(nextAvail.x() + (nextAvail.width() - nw) / 2,
                           nextAvail.y() + (nextAvail.height() - nh) / 2, nw, nh);
        } else {
            return;
        }
    }

    // Account for reparented WM decoration height/width if any
    const Atom netFrameExtents = XInternAtom(dpy, "_NET_FRAME_EXTENTS", False);
    Atom actualType = 0L;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* extData = nullptr;
    int leftExt = 0, rightExt = 0, topExt = 0, bottomExt = 0;
    if (XGetWindowProperty(dpy, w, netFrameExtents, 0, 4, False, XA_CARDINAL,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &extData) == Success && extData) {
        if (nitems >= 4) {
            auto* arr = reinterpret_cast<unsigned long*>(extData);
            leftExt = static_cast<int>(arr[0]);
            rightExt = static_cast<int>(arr[1]);
            topExt = static_cast<int>(arr[2]);
            bottomExt = static_cast<int>(arr[3]);
        }
        XFree(extData);
    }

    const int finalW = qMax(200, target.width() - leftExt - rightExt);
    const int finalH = qMax(150, target.height() - topExt - bottomExt);
    XMoveResizeWindow(dpy, w, target.x(), target.y(), static_cast<unsigned int>(finalW), static_cast<unsigned int>(finalH));
    XFlush(dpy);
}
