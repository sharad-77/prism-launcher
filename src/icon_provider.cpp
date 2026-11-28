#include "icon_provider.h"

#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QPainter>
#include <QStandardPaths>
#include <QUrl>

AppIconProvider::AppIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

QString AppIconProvider::findIconFileFallback(const QString& iconName) {
    if (iconName.isEmpty()) return {};
    static const QStringList kDirs = {
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons/hicolor/256x256/apps"),
        QDir::homePath() + QStringLiteral("/.local/share/icons/hicolor/128x128/apps"),
        QDir::homePath() + QStringLiteral("/.local/share/icons/hicolor/48x48/apps"),
        QStringLiteral("/usr/share/icons/Papirus/48x48/apps"),
        QStringLiteral("/usr/share/icons/Papirus-Dark/48x48/apps"),
        QStringLiteral("/usr/share/icons/hicolor/512x512/apps"),
        QStringLiteral("/usr/share/icons/hicolor/256x256/apps"),
        QStringLiteral("/usr/share/icons/hicolor/128x128/apps"),
        QStringLiteral("/usr/share/icons/hicolor/scalable/apps"),
        QStringLiteral("/usr/share/pixmaps"),
    };
    static const QStringList kExts = {QStringLiteral(""), QStringLiteral(".svg"), QStringLiteral(".png"), QStringLiteral(".xpm")};
    for (const QString& dir : kDirs) {
        for (const QString& ext : kExts) {
            const QString candidate = dir + QLatin1Char('/') + iconName + ext;
            if (QFileInfo::exists(candidate)) {
                return candidate;
            }
        }
    }
    return {};
}

QPixmap AppIconProvider::requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) {
    const int target = (requestedSize.isValid() && requestedSize.width() > 0) ? requestedSize.width() : 64;
    const QString decoded = QUrl::fromPercentEncoding(id.toUtf8());

    QIcon icon;
    if (decoded.startsWith(QStringLiteral("builtin:"))) {
        const QString name = decoded.mid(8);
        icon = QIcon(QStringLiteral(":/icons/") + name + QStringLiteral(".svg"));
    } else if (decoded.startsWith(QStringLiteral("file:"))) {
        const QString path = decoded.mid(5);
        if (QFileInfo::exists(path)) {
            icon = QIcon(path);
        }
    } else if (decoded.startsWith(QStringLiteral("theme:"))) {
        const QString name = decoded.mid(6);
        if (QFileInfo::exists(name)) {
            icon = QIcon(name);
        } else {
            icon = QIcon::fromTheme(name);
            if (icon.isNull()) {
                const QString found = findIconFileFallback(name);
                if (!found.isEmpty()) icon = QIcon(found);
            }
        }
    } else if (QFileInfo::exists(decoded)) {
        icon = QIcon(decoded);
    } else {
        icon = QIcon::fromTheme(decoded);
        if (icon.isNull()) {
            const QString found = findIconFileFallback(decoded);
            if (!found.isEmpty()) icon = QIcon(found);
        }
    }

    if (icon.isNull()) {
        icon = QIcon(QStringLiteral(":/icons/app.svg"));
    }

    QPixmap pm = icon.pixmap(target, target);
    if (pm.isNull()) {
        pm = QPixmap(target, target);
        pm.fill(Qt::transparent);
    }
    if (size) {
        *size = pm.size();
    }
    return pm;
}
