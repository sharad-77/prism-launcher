#pragma once

#include <QList>
#include <QString>

struct X11WindowInfo {
    unsigned long winId = 0;
    QString title;
    QString wmClass;
    QString appName;
    QString iconId;
    QString monitorLabel;
    int workspace = 0;
};

enum class WindowTileAction {
    LeftHalf,
    RightHalf,
    TopHalf,
    BottomHalf,
    Maximize,
    Center,
    Minimize,
    MoveNextMonitor,
};

class WindowManager {
public:
    static QList<X11WindowInfo> listOpenWindows(unsigned long excludeWinId = 0);
    static void focusWindow(unsigned long winId);
    static void closeWindow(unsigned long winId);
    static void applyTileAction(unsigned long winId, WindowTileAction action);
};
