#ifndef DACOVIEWER_HUFFMANGRAPH_H
#define DACOVIEWER_HUFFMANGRAPH_H
#include "huffmantree.h"
#include <QtQuick/QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class HuffmanGraph : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double zoom READ zoom NOTIFY viewportChanged)
    Q_PROPERTY(QPointF center READ center NOTIFY viewportChanged)
    Q_PROPERTY(bool moving MEMBER m_moving NOTIFY movingChanged)
    Q_PROPERTY(QString selected MEMBER m_selected NOTIFY highlightChanged)
    Q_PROPERTY(QString inspected MEMBER m_inspected NOTIFY highlightChanged)
    Q_PROPERTY(int progress MEMBER m_progress NOTIFY highlightChanged)
public:
    HuffmanGraph();
    void paint(QPainter *painter) override;
    double zoom() const { return m_scale / pitch; }
    QPointF center() const { return m_center; }
    Q_INVOKABLE void load(const QStringList &words, int alphabet);
    Q_INVOKABLE void fit();
    Q_INVOKABLE void reset();
    Q_INVOKABLE void zoomBy(double factor);
    Q_INVOKABLE void focusPath(const QString &prefix);
    Q_INVOKABLE void reveal(const QString &prefix);
    Q_INVOKABLE QPointF position(const QString &prefix) const;
    Q_INVOKABLE QString describe(const QString &prefix) const;

signals:
    void viewportChanged();
    void movingChanged();
    void highlightChanged();
    void inspect(const QString &prefix);

protected:
    void geometryChange(const QRectF &now, const QRectF &old) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;

private:
    using Node = dacoviewer::HuffmanTree::Node;
    static constexpr double pitch = 106;
    dacoviewer::HuffmanTree m_tree;
    int m_alphabet = 1, m_progress = 0;
    QString m_selected, m_inspected;
    bool m_moving = false, m_fitted = true;
    double m_scale = pitch, m_level = 76;
    QPointF m_center;
    enum class Drag { None, Click, Pan, Move, Map };
    Drag m_drag = Drag::None;
    int m_pressed = -1;
    QPointF m_start;

    QRectF plot() const;
    QRectF mapArea() const;
    QTransform transform(bool miniature = false) const;
    void changed();
    void magnify(double factor, QPointF anchor);
    void navigate(QPointF point);
    QSizeF labelSize(const Node &node) const;
    int hit(QPointF point) const;
    bool expand(int index);
    QString label(const Node &node) const;
    void drawTree(QPainter &painter, bool miniature) const;
};
#endif
