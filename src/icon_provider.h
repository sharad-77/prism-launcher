#pragma once

#include <QQuickImageProvider>
#include <QPixmap>
#include <QSize>
#include <QString>

/**
 * Resolves `image://appicon/...` requests cleanly for theme icons, absolute SVG/PNG paths,
 * and embedded `:/icons/...` resources.
 */
class AppIconProvider : public QQuickImageProvider {
public:
    AppIconProvider();
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override;

private:
    static QString findIconFileFallback(const QString& iconName);
};
