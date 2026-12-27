#ifndef DACOVIEWER_PNGSURFACE_H
#define DACOVIEWER_PNGSURFACE_H
#include <QtQuick/QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class PngSurface : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap view MEMBER m_view NOTIFY viewChanged)
public:
    PngSurface()
    {
        connect(this, &PngSurface::viewChanged, this, [this] { update(); });
    }
    void paint(QPainter *painter) override;
signals:
    void viewChanged();

private:
    QVariantMap m_view;
};
#endif
