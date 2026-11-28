#pragma once

#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>

namespace EnvUtils {

/**
 * Return a clean process environment for spawned desktop apps, stripping any
 * AppImage/Electron/Qt runtime variables inherited by the launcher itself.
 */
inline QProcessEnvironment cleanEnvironment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    static const char* const kStripVars[] = {
        "ELECTRON_RUN_AS_NODE",
        "APPIMAGE",
        "APPDIR",
        "OWD",
        "ARGV0",
        "QT_PLUGIN_PATH",
        "QT_QPA_PLATFORM",
        "QT_QPA_PLATFORM_PLUGIN_PATH",
        "QML_IMPORT_PATH",
        "QML2_IMPORT_PATH",
        "LD_LIBRARY_PATH",
        "PYTHONHOME",
        "PYTHONPATH",
        "GIO_LAUNCHED_DESKTOP_FILE",
        "GIO_LAUNCHED_DESKTOP_FILE_PID",
        "CHROME_DESKTOP",
        "T3CODE_CLI_PATH",
        "T3CODE_DESKTOP_HOST_SCOPE",
        "ANTIGRAVITY_SOURCE_METADATA",
        "GDK_BACKEND",
    };
    for (const char* key : kStripVars) {
        env.remove(QLatin1String(key));
    }
    const QString origLd = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PRISM_ORIG_LD_LIBRARY_PATH"));
    if (!origLd.isEmpty()) {
        env.insert(QStringLiteral("LD_LIBRARY_PATH"), origLd);
    }
    const QString origXdg = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PRISM_ORIG_XDG_DATA_DIRS"));
    if (!origXdg.isEmpty()) {
        env.insert(QStringLiteral("XDG_DATA_DIRS"), origXdg);
    }
    const QString origQpa = QProcessEnvironment::systemEnvironment().value(QStringLiteral("PRISM_ORIG_QT_QPA_PLATFORM"));
    if (!origQpa.isEmpty()) {
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), origQpa);
    }
    env.remove(QStringLiteral("PRISM_ORIG_LD_LIBRARY_PATH"));
    env.remove(QStringLiteral("PRISM_ORIG_XDG_DATA_DIRS"));
    env.remove(QStringLiteral("PRISM_ORIG_QT_QPA_PLATFORM"));
    return env;
}

inline bool launchDetached(const QString& program, const QStringList& args = {}, const QString& workingDir = {}) {
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    proc.setProcessEnvironment(cleanEnvironment());
    if (!workingDir.isEmpty()) {
        proc.setWorkingDirectory(workingDir);
    }
    return proc.startDetached();
}

}  // namespace EnvUtils
