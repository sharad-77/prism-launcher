#include "icon_provider.h"
#include "launcher_controller.h"
#include "settings_manager.h"
#include "x11_hotkey.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCursor>
#include <QDateTime>
#include <QDebug>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QScreen>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWindow>

namespace {

QString instanceServerName() {
    const QString user = qEnvironmentVariable("USER", QStringLiteral("user"));
    return QStringLiteral("prism-launcher-") + user;
}

void positionOnActiveMonitor(QQuickWindow* win) {
    if (!win) return;
    QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    const QRect geom = screen->availableGeometry();
    const int x = geom.x() + (geom.width() - win->width()) / 2;
    const int y = geom.y() + qRound(geom.height() * 0.16);
    win->setPosition(x, y);
}

}  // namespace

int main(int argc, char* argv[]) {
    // Global hotkeys and window management require X11/XWayland (xcb).
    if (!qEnvironmentVariableIsEmpty("DISPLAY") &&
        qEnvironmentVariable("QT_QPA_PLATFORM") != QLatin1String("offscreen")) {
        if (!qEnvironmentVariableIsSet("PRISM_ORIG_QT_QPA_PLATFORM") &&
            qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            qputenv("PRISM_ORIG_QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM"));
        }
        qputenv("QT_QPA_PLATFORM", "xcb");
    }
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Prism Launcher"));
    app.setApplicationVersion(QStringLiteral("1.0.1"));
    app.setOrganizationName(QStringLiteral("Prism"));
    app.setQuitOnLastWindowClosed(false);
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/prism-launcher.svg")));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption bgOpt({QStringLiteral("b"), QStringLiteral("background")}, QStringLiteral("Start hidden in background"));
    QCommandLineOption toggleOpt({QStringLiteral("t"), QStringLiteral("toggle")}, QStringLiteral("Toggle launcher window"));
    QCommandLineOption cbOpt({QStringLiteral("c"), QStringLiteral("clipboard")}, QStringLiteral("Open clipboard history"));
    QCommandLineOption winOpt({QStringLiteral("w"), QStringLiteral("windows")}, QStringLiteral("Open window switcher"));
    parser.addOption(bgOpt);
    parser.addOption(toggleOpt);
    parser.addOption(cbOpt);
    parser.addOption(winOpt);
    parser.process(app);

    QString ipcCmd = QStringLiteral("show");
    if (parser.isSet(toggleOpt)) ipcCmd = QStringLiteral("toggle");
    else if (parser.isSet(cbOpt)) ipcCmd = QStringLiteral("clipboard");
    else if (parser.isSet(winOpt)) ipcCmd = QStringLiteral("windows");

    // Single-instance IPC
    const QString sockName = instanceServerName();
    {
        QLocalSocket probe;
        probe.connectToServer(sockName);
        if (probe.waitForConnected(200)) {
            if (!parser.isSet(bgOpt)) {
                probe.write(ipcCmd.toUtf8());
                probe.flush();
                probe.waitForBytesWritten(200);
            }
            return 0;
        }
    }
    QLocalServer::removeServer(sockName);
    QLocalServer ipcServer;
    ipcServer.listen(sockName);

    SettingsManager settings;
    LauncherController controller(&settings);
    X11HotkeyManager hotkeyMgr;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("appicon"), new AppIconProvider());
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("settings"), &settings);
    engine.rootContext()->setContextProperty(QStringLiteral("x11Helper"), &hotkeyMgr);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    auto* mainWin = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!mainWin) return 1;

    controller.setLauncherWindowId(static_cast<unsigned long>(mainWin->winId()));

    qint64 lastOutsideHideMs = 0;

    auto focusLauncherNow = [mainWin, &hotkeyMgr]() {
        const unsigned long wid = static_cast<unsigned long>(mainWin->winId());
        mainWin->raise();
        mainWin->requestActivate();
        X11HotkeyManager::activateWindowById(wid, hotkeyMgr.currentEventTimestamp());
        X11HotkeyManager::forceInputFocus(wid);
    };

    auto showWindowClean = [&]() {
        lastOutsideHideMs = 0;
        positionOnActiveMonitor(mainWin);
        hotkeyMgr.setSuspendFocusGuard(controller.settingsOpen());
        hotkeyMgr.beginFocusSession(mainWin, 24);
        X11HotkeyManager::configureFramelessShadowWindow(mainWin, 24);
        mainWin->show();
        X11HotkeyManager::configureFramelessShadowWindow(mainWin, 24);
        focusLauncherNow();
        QTimer::singleShot(35, mainWin, [&controller, mainWin, &hotkeyMgr, focusLauncherNow]() {
            if (controller.windowVisible() && !controller.settingsOpen() &&
                !mainWin->isActive() && !hotkeyMgr.shouldHideOnFocusLoss()) {
                focusLauncherNow();
            }
        });
    };

    QObject::connect(&controller, &LauncherController::requestShowOnActiveScreen, showWindowClean);
    QObject::connect(&controller, &LauncherController::requestHideWindow, [mainWin, &hotkeyMgr]() {
        hotkeyMgr.endFocusSession();
        mainWin->hide();
    });
    QObject::connect(&controller, &LauncherController::settingsOpenChanged, &hotkeyMgr, [&]() {
        hotkeyMgr.setSuspendFocusGuard(controller.settingsOpen());
        if (!controller.settingsOpen() && controller.windowVisible()) {
            focusLauncherNow();
        }
    });
    QObject::connect(&hotkeyMgr, &X11HotkeyManager::outsideClickDetected, &controller, [&]() {
        if (controller.windowVisible() && !controller.settingsOpen()) {
            lastOutsideHideMs = QDateTime::currentMSecsSinceEpoch();
            controller.hideLauncher();
        }
    }, Qt::QueuedConnection);
    QObject::connect(&hotkeyMgr, &X11HotkeyManager::reclaimFocusRequested, mainWin, [&]() {
        if (controller.windowVisible() && !controller.settingsOpen() &&
            !hotkeyMgr.shouldHideOnFocusLoss()) {
            focusLauncherNow();
        }
    }, Qt::QueuedConnection);

    // System Tray Icon
    QSystemTrayIcon tray(QIcon(QStringLiteral(":/icons/prism-launcher.svg")), &app);

    auto applyHotkeyRegistration = [&](const QString& shortcut, bool notifyOnFailure) {
        const bool ok = hotkeyMgr.registerHotkey(shortcut);
        controller.setHotkeyWarning(hotkeyMgr.hotkeyWarning());
        if (!ok) {
            qWarning().noquote() << "[Prism Hotkey]" << hotkeyMgr.lastError();
            tray.setToolTip(QStringLiteral("Prism Launcher (%1 — shortcut conflict!)").arg(shortcut));
            controller.showToast(QStringLiteral("Shortcut %1 blocked — check Settings").arg(shortcut));
            if (notifyOnFailure && QSystemTrayIcon::supportsMessages()) {
                tray.showMessage(
                    QStringLiteral("Prism Shortcut Conflict (%1)").arg(shortcut),
                    hotkeyMgr.lastError(),
                    QSystemTrayIcon::Warning,
                    6000);
            }
        } else {
            tray.setToolTip(QStringLiteral("Prism Launcher (%1)").arg(shortcut));
            if (!hotkeyMgr.hotkeyWarning().isEmpty()) {
                qWarning().noquote() << "[Prism Hotkey]" << hotkeyMgr.hotkeyWarning();
            }
        }
    };

    QObject::connect(&hotkeyMgr, &X11HotkeyManager::hotkeyTriggered, &controller, &LauncherController::toggleLauncher);
    QObject::connect(&settings, &SettingsManager::hotkeyChanged, &hotkeyMgr, [&](const QString& newHk) {
        applyHotkeyRegistration(newHk, true);
    });

    QObject::connect(&ipcServer, &QLocalServer::newConnection, &ipcServer, [&]() {
        while (auto* conn = ipcServer.nextPendingConnection()) {
            QObject::connect(conn, &QLocalSocket::readyRead, conn, [conn, &controller]() {
                const QString cmd = QString::fromUtf8(conn->readAll()).trimmed();
                if (cmd == QStringLiteral("toggle")) controller.toggleLauncher();
                else if (cmd == QStringLiteral("clipboard")) controller.showLauncher(QStringLiteral("clipboard"));
                else if (cmd == QStringLiteral("windows")) controller.showLauncher(QStringLiteral("windows"));
                else controller.showLauncher(QStringLiteral("root"));
                conn->deleteLater();
            });
        }
    });

    QMenu trayMenu;
    QAction* openAct = trayMenu.addAction(QStringLiteral("Open Launcher"));
    QAction* cbAct = trayMenu.addAction(QStringLiteral("Clipboard History"));
    QAction* winAct = trayMenu.addAction(QStringLiteral("Switch Windows"));
    trayMenu.addSeparator();
    QAction* prefsAct = trayMenu.addAction(QStringLiteral("Preferences..."));
    QAction* quitAct = trayMenu.addAction(QStringLiteral("Quit Prism"));
    QObject::connect(openAct, &QAction::triggered, &controller, [&]() { controller.showLauncher(); });
    QObject::connect(cbAct, &QAction::triggered, &controller, [&]() { controller.showLauncher(QStringLiteral("clipboard")); });
    QObject::connect(winAct, &QAction::triggered, &controller, [&]() { controller.showLauncher(QStringLiteral("windows")); });
    QObject::connect(prefsAct, &QAction::triggered, &controller, [&]() {
        controller.showLauncher();
        controller.setSettingsOpen(true);
    });
    QObject::connect(quitAct, &QAction::triggered, &app, &QApplication::quit);
    tray.setContextMenu(&trayMenu);
    QObject::connect(&tray, &QSystemTrayIcon::activated, &controller, [&](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            if (!controller.windowVisible() &&
                lastOutsideHideMs > 0 &&
                (QDateTime::currentMSecsSinceEpoch() - lastOutsideHideMs) < 350) {
                lastOutsideHideMs = 0;
                return;
            }
            controller.toggleLauncher();
        }
    });
    tray.show();
    applyHotkeyRegistration(settings.hotkey(), true);

    if (!parser.isSet(bgOpt)) {
        QTimer::singleShot(50, &controller, [&]() {
            if (ipcCmd == QStringLiteral("clipboard")) controller.showLauncher(QStringLiteral("clipboard"));
            else if (ipcCmd == QStringLiteral("windows")) controller.showLauncher(QStringLiteral("windows"));
            else controller.showLauncher(QStringLiteral("root"));
        });
    }

    return app.exec();
}
