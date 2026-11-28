#pragma once

#include "pack.hpp"

#include <QHash>
#include <QPixmap>
#include <QRect>
#include <QWidget>

class QMouseEvent;
class QPaintEvent;
class QWheelEvent;

class MapView final : public QWidget {
    Q_OBJECT
public:
    enum class Tool { Paint, Fill, Select };
    explicit MapView(QWidget* parent = nullptr);
    void setLevel(chiplab::Level* level);
    void setLayer(bool top);
    void setComposite(bool composite);
    void setSelectedTile(int tile);
    void setBrushSize(int cells);
    void setTool(Tool tool);
    void zoomBy(qreal amount);
    void resetZoom();
    void centerMap();
    void copySelection();
    void pasteSelection();
    void setDiagnosticCell(int cell);
    void setSpecialOverlay(bool enabled);
    void setGridVisible(bool enabled);
    void setReadOnly(bool enabled);
signals:
    void tilesChanged(QVector<int> cells, QVector<int> before, QVector<int> after, bool topLayer);
    void tilePicked(int tile);
    void zoomChanged(int percent);
    void cellHovered(int x, int y, int top, int bottom);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
private:
    QRectF mapRect() const;
    void zoomAt(QPointF anchor, qreal amount);
    QPoint cellAt(QPointF position) const;
    void paintBrush(QPoint center);
    void floodFill(QPoint start);
    void commitPreview();
    void drawTile(QPainter& painter, int id, const QRectF& target);
    chiplab::Level* m_level{};
    bool m_topLayer{true};
    bool m_composite{};
    bool m_specialOverlay{true};
    bool m_gridVisible{true};
    bool m_readOnly{};
    bool m_painting{};
    bool m_panning{};
    bool m_selecting{};
    Tool m_tool{Tool::Paint};
    int m_tile{1};
    int m_brushSize{1};
    qreal m_zoom{1.0};
    QPointF m_pan{};
    QPointF m_panStart{};
    bool m_panMoved{};
    Qt::MouseButton m_panButton{Qt::NoButton};
    QPoint m_dragStart{-1, -1};
    QPoint m_lastCell{-1, -1};
    QRect m_selection;
    QHash<int, int> m_preview;
    QHash<int, int> m_before;
    QVector<QVector<int>> m_clipboard;
    bool m_clipboardTop{};
    int m_diagnosticCell{-1};
    QHash<int, QPixmap> m_tilePixmaps;
};
