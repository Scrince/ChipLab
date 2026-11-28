#include "mapview.hpp"
#include "tilecatalog.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QSet>
#include <QWheelEvent>

#include <algorithm>
#include <queue>

MapView::MapView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(500, 500);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}
void MapView::setLevel(chiplab::Level* level) { m_level = level; m_preview.clear(); m_before.clear(); m_selection = {}; m_diagnosticCell = -1; update(); }
void MapView::setLayer(bool top) { m_topLayer = top; update(); }
void MapView::setComposite(bool composite) { m_composite = composite; update(); }
void MapView::setSelectedTile(int tile) { m_tile = std::clamp(tile, 0, 255); }
void MapView::setBrushSize(int cells) { m_brushSize = std::clamp(cells, 1, 16); }
void MapView::setTool(Tool tool) { m_tool = tool; m_painting = false; m_selecting = false; m_selection = {}; update(); }
void MapView::setDiagnosticCell(int cell) { m_diagnosticCell = cell >= 0 && cell < chiplab::kCells ? cell : -1; update(); }
void MapView::setSpecialOverlay(bool enabled) { m_specialOverlay = enabled; update(); }
void MapView::setGridVisible(bool enabled) { m_gridVisible = enabled; update(); }
void MapView::setReadOnly(bool enabled) { m_readOnly = enabled; }
void MapView::zoomBy(qreal amount) {
    const auto center = rect().center();
    const auto before = cellAt(center);
    m_zoom = std::clamp(m_zoom * amount, 0.5, 4.0);
    const auto after = cellAt(center);
    if (before.x() >= 0 && after.x() >= 0) m_pan += QPointF((after.x()-before.x())*mapRect().width()/32.0, (after.y()-before.y())*mapRect().height()/32.0);
    emit zoomChanged(static_cast<int>(m_zoom * 100)); update();
}
void MapView::resetZoom() { m_zoom = 1.0; m_pan = {}; emit zoomChanged(100); update(); }
void MapView::centerMap() { m_pan = {}; update(); }

QRectF MapView::mapRect() const {
    const qreal side = std::min(width(), height()) * m_zoom;
    return QRectF((width()-side)/2.0 + m_pan.x(), (height()-side)/2.0 + m_pan.y(), side, side);
}
void MapView::zoomAt(QPointF anchor, qreal amount) {
    const QRectF before=mapRect();
    if(before.width()<=0||before.height()<=0)return;
    const qreal u=(anchor.x()-before.left())/before.width();
    const qreal v=(anchor.y()-before.top())/before.height();
    m_zoom=std::clamp(m_zoom*amount,0.5,4.0);
    const qreal side=std::min(width(),height())*m_zoom;
    m_pan=QPointF(anchor.x()-u*side-(width()-side)/2.0,
                  anchor.y()-v*side-(height()-side)/2.0);
    emit zoomChanged(static_cast<int>(m_zoom*100)); update();
}
QPoint MapView::cellAt(QPointF position) const {
    const auto board = mapRect();
    if (!board.contains(position)) return {-1,-1};
    const int x = static_cast<int>((position.x()-board.left()) * 32.0 / board.width());
    const int y = static_cast<int>((position.y()-board.top()) * 32.0 / board.height());
    if (x < 0 || x >= 32 || y < 0 || y >= 32) return {-1,-1};
    return {x,y};
}

void MapView::drawTile(QPainter& painter, int id, const QRectF& target) {
    if (!m_tilePixmaps.contains(id)) {
        const auto icon = chiplab::tileIcon(id, 64);
        m_tilePixmaps.insert(id, icon.pixmap(QSize(64,64)));
    }
    const auto& pixmap = m_tilePixmaps[id];
    if (!pixmap.isNull()) painter.drawPixmap(target, pixmap, pixmap.rect());
    else {
        painter.fillRect(target, QColor(95,80,90));
        painter.setPen(Qt::white); painter.drawText(target, Qt::AlignCenter, QStringLiteral("%1").arg(id,2,16,QLatin1Char('0')).toUpper());
    }
}

void MapView::paintEvent(QPaintEvent*) {
    QPainter painter(this); painter.fillRect(rect(), QColor(31,34,38));
    if (!m_level) return;
    const auto board = mapRect();
    painter.fillRect(board, QColor(17,20,22));
    const qreal cellW = board.width()/32.0, cellH = board.height()/32.0;
    const auto& active = m_topLayer ? m_level->top : m_level->bottom;
    for (int y=0; y<32; ++y) for (int x=0; x<32; ++x) {
        const int index=y*32+x; const QRectF box(board.left()+x*cellW, board.top()+y*cellH, cellW, cellH);
        const int lower=m_level->bottom[index], upper=m_level->top[index];
        if (m_composite) { drawTile(painter, lower, box); if (upper != 0) drawTile(painter, upper, box); }
        else drawTile(painter, active[index], box);
        if (m_preview.contains(index)) {
            painter.fillRect(box, QColor(30,110,220,100));
            painter.setOpacity(0.95); drawTile(painter, m_preview[index], box); painter.setOpacity(1.0);
        }
    }
    if(m_gridVisible){
        painter.save(); painter.setRenderHint(QPainter::Antialiasing,false);
        painter.setPen(QPen(QColor(38,44,48,92),1));
        for(int i=1;i<32;++i){
            const qreal x=board.left()+i*cellW, y=board.top()+i*cellH;
            painter.drawLine(QPointF(x,board.top()),QPointF(x,board.bottom()));
            painter.drawLine(QPointF(board.left(),y),QPointF(board.right(),y));
        }
        painter.setPen(QPen(QColor(38,44,48,125),1)); painter.setBrush(Qt::NoBrush); painter.drawRect(board);
        painter.restore();
    }
    if (m_specialOverlay) {
        const auto center = [&board](int x, int y) { return QPointF(board.left()+(x+0.5)*board.width()/32.0, board.top()+(y+0.5)*board.height()/32.0); };
        const auto word = [](const QByteArray& bytes, int offset) { return static_cast<int>(static_cast<quint8>(bytes[offset])) | (static_cast<int>(static_cast<quint8>(bytes[offset+1])) << 8); };
        for (const auto& field : m_level->fields) {
            if (field.id == 10 && field.raw.size() % 2 == 0) {
                painter.setPen(QPen(QColor(210,90,255,235), std::max(2.0,board.width()/150.0)));
                painter.setBrush(Qt::NoBrush);
                for (int offset=0, record=0; offset<field.raw.size(); offset+=2, ++record) {
                    const int x=static_cast<quint8>(field.raw[offset]), y=static_cast<quint8>(field.raw[offset+1]);
                    if(x>=32||y>=32) continue;
                    const auto p=center(x,y); const qreal radius=board.width()/45.0;
                    painter.drawEllipse(p,radius,radius);
                    painter.setPen(Qt::white); painter.drawText(QRectF(p.x()-8,p.y()-8,16,16),Qt::AlignCenter,QStringLiteral("C%1").arg(record+1));
                    painter.setPen(QPen(QColor(210,90,255,235), std::max(2.0,board.width()/150.0)));
                }
                continue;
            }
            const int recordSize = field.id == 4 ? 10 : field.id == 5 ? 8 : 0;
            if (!recordSize || field.raw.size() % recordSize) continue;
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setFont(QFont(font().family(), std::max(7, static_cast<int>(board.width()/100.0)), QFont::Bold));
            for (int offset=0, record=0; offset<field.raw.size(); offset+=recordSize, ++record) {
                const int x1=word(field.raw,offset), y1=word(field.raw,offset+2);
                const int x2=word(field.raw,offset+(field.id==4?4:4)), y2=word(field.raw,offset+(field.id==4?6:6));
                if(x1>=32||y1>=32||x2>=32||y2>=32) continue;
                const QColor color = field.id==4 ? QColor(255,115,40,230) : QColor(70,205,255,230);
                const QPointF a=center(x1,y1), b=center(x2,y2);
                painter.setPen(QPen(color, std::max(2.0,board.width()/180.0), Qt::DashLine)); painter.drawLine(a,b);
                painter.setBrush(color); painter.setPen(Qt::NoPen); painter.drawEllipse(a,std::max(3.0,board.width()/85.0),std::max(3.0,board.width()/85.0));
                painter.drawEllipse(b,std::max(3.0,board.width()/85.0),std::max(3.0,board.width()/85.0));
                painter.setPen(Qt::white); painter.drawText(QRectF(a.x()-8,a.y()-8,16,16),Qt::AlignCenter,QString::number(record+1));
            }
        }
        painter.setRenderHint(QPainter::Antialiasing,false);
    }
    painter.setPen(QPen(QColor(85,190,240), 2)); painter.setBrush(Qt::NoBrush);
    if (m_selecting && m_dragStart.x() >= 0 && m_lastCell.x() >= 0) {
        const QRect cells(m_dragStart, m_lastCell); painter.drawRect(QRectF(board.left()+cells.left()*cellW,board.top()+cells.top()*cellH,(cells.width()+1)*cellW,(cells.height()+1)*cellH));
    } else if (!m_selection.isNull()) {
        painter.drawRect(QRectF(board.left()+m_selection.left()*cellW,board.top()+m_selection.top()*cellH,m_selection.width()*cellW,m_selection.height()*cellH));
    }
    if (m_diagnosticCell >= 0) {
        painter.setPen(QPen(QColor(255,70,70), 3));
        painter.drawRect(QRectF(board.left()+(m_diagnosticCell%32)*cellW,
                                board.top()+(m_diagnosticCell/32)*cellH,cellW,cellH));
    }
    painter.setPen(QPen(QColor(125,132,139), 2)); painter.drawRect(board);
}

void MapView::paintBrush(QPoint center) {
    if (center.x()<0) return;
    const int offset=(m_brushSize-1)/2;
    for (int y=0;y<m_brushSize;++y) for (int x=0;x<m_brushSize;++x) {
        const int px=center.x()+x-offset, py=center.y()+y-offset;
        if(px<0||px>=32||py<0||py>=32) continue;
        const int index=py*32+px;
        if (!m_before.contains(index)) m_before.insert(index,(m_topLayer?m_level->top:m_level->bottom)[index]);
        m_preview[index]=m_tile;
    }
    update();
}
void MapView::floodFill(QPoint start) {
    if (start.x()<0) return;
    const auto& layer=m_topLayer?m_level->top:m_level->bottom;
    const int target=layer[start.y()*32+start.x()]; if(target==m_tile) return;
    QVector<int> cells; QSet<int> visited; std::queue<int> pending;
    pending.push(start.y()*32+start.x());
    while(!pending.empty()) {
        int index=pending.front();pending.pop(); if(visited.contains(index)) continue; visited.insert(index);
        if(layer[index]!=target) continue; cells.push_back(index);
        const int x=index%32,y=index/32;
        if(x>0)pending.push(index-1); if(x<31)pending.push(index+1); if(y>0)pending.push(index-32); if(y<31)pending.push(index+32);
    }
    QVector<int> before(cells.size(),target), after(cells.size(),m_tile);
    emit tilesChanged(cells,before,after,m_topLayer);
}

void MapView::mousePressEvent(QMouseEvent* event) {
    const auto pos=event->position(); const auto cell=cellAt(pos);
    if(event->button()==Qt::MiddleButton||event->button()==Qt::RightButton) { m_panning=true; m_panMoved=false; m_panButton=event->button(); m_panStart=pos-m_pan; setCursor(Qt::ClosedHandCursor); return; }
    if(m_readOnly) return;
    if(event->button()==Qt::RightButton && cell.x()>=0) { emit tilePicked((m_topLayer?m_level->top:m_level->bottom)[cell.y()*32+cell.x()]); return; }
    if(event->button()!=Qt::LeftButton||cell.x()<0||!m_level)return;
    setFocus(); m_lastCell=cell;
    if(m_tool==Tool::Fill){floodFill(cell);return;}
    if(m_tool==Tool::Select){m_dragStart=cell;m_selecting=true;m_selection={};update();return;}
    m_preview.clear();m_before.clear();m_painting=true;paintBrush(cell);
}
void MapView::mouseMoveEvent(QMouseEvent* event) {
    const auto pos=event->position();
    if(m_panning){m_panMoved=true;m_pan=pos-m_panStart;update();return;}
    const auto cell=cellAt(pos);
    if (m_level && cell.x() >= 0) { const int index=cell.y()*32+cell.x(); emit cellHovered(cell.x(),cell.y(),m_level->top[index],m_level->bottom[index]); }
    else emit cellHovered(-1,-1,0,0);
    if(m_painting&&(event->buttons()&Qt::LeftButton)&&cell!=m_lastCell){m_lastCell=cell;paintBrush(cell);}
    else if(m_selecting&&(event->buttons()&Qt::LeftButton)&&cell.x()>=0){m_lastCell=cell;update();}
}
void MapView::mouseReleaseEvent(QMouseEvent* event) {
    if(event->button()==Qt::MiddleButton||event->button()==Qt::RightButton){
        if(m_panning&&event->button()==m_panButton){
            m_panning=false; setCursor(Qt::ArrowCursor);
            if(event->button()==Qt::RightButton&&!m_panMoved&&!m_readOnly){const auto cell=cellAt(event->position());if(cell.x()>=0&&m_level)emit tilePicked((m_topLayer?m_level->top:m_level->bottom)[cell.y()*32+cell.x()]);}
            m_panButton=Qt::NoButton;
        }
        return;
    }
    if(event->button()!=Qt::LeftButton)return;
    if(m_painting){m_painting=false;commitPreview();}
    if(m_selecting){m_selecting=false;const QPoint end=cellAt(event->position());if(end.x()>=0)m_lastCell=end;if(m_dragStart.x()>=0&&m_lastCell.x()>=0)m_selection=QRect(m_dragStart,m_lastCell).normalized();update();}
}
void MapView::wheelEvent(QWheelEvent* event){zoomAt(event->position(),event->angleDelta().y()>0?1.15:1.0/1.15);event->accept();}

void MapView::commitPreview() {
    if(m_preview.isEmpty())return;
    QVector<int> cells,before,after; cells.reserve(m_preview.size());
    for(auto it=m_preview.cbegin();it!=m_preview.cend();++it){if(it.value()==m_before.value(it.key()))continue;cells.push_back(it.key());before.push_back(m_before.value(it.key()));after.push_back(it.value());}
    m_preview.clear();m_before.clear();if(!cells.isEmpty())emit tilesChanged(cells,before,after,m_topLayer);update();
}
void MapView::copySelection(){
    if(!m_level||m_selection.isNull())return;m_clipboard.clear();m_clipboardTop=m_topLayer;
    const auto& layer=m_topLayer?m_level->top:m_level->bottom;
    for(int y=m_selection.top();y<=m_selection.bottom();++y){QVector<int> row;for(int x=m_selection.left();x<=m_selection.right();++x)row.push_back(layer[y*32+x]);m_clipboard.push_back(row);}
}
void MapView::pasteSelection(){
    if(!m_level||m_clipboard.isEmpty())return;
    const QPoint start=m_selection.isNull()?m_lastCell:m_selection.topLeft();if(start.x()<0)return;
    const auto& layer=m_topLayer?m_level->top:m_level->bottom;QVector<int> cells,before,after;
    for(int y=0;y<m_clipboard.size();++y)for(int x=0;x<m_clipboard[y].size();++x){int px=start.x()+x,py=start.y()+y;if(px>=32||py>=32)continue;int i=py*32+px;cells.push_back(i);before.push_back(layer[i]);after.push_back(m_clipboard[y][x]);}
    if(!cells.isEmpty())emit tilesChanged(cells,before,after,m_topLayer);
}
