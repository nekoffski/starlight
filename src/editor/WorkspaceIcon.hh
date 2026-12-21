#pragma once

#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QPolygonF>
#include <kcore/Concepts.hh>

#include "EditorTheme.hh"

namespace sl::editor {

class WorkspaceIcon final : public kc::StaticClass {
   public:
    // Draw in a 16 px square with a high-resolution backing for scaled
    // displays.
    static QIcon draw(const QColor& color, auto paint) {
        QPixmap icon(32, 32);
        icon.setDevicePixelRatio(2);
        icon.fill(Qt::transparent);
        QPainter painter(&icon);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(
            QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
        );
        paint(painter);
        painter.end();
        return QIcon(icon);
    }

    static QIcon folder(const QColor& color) {
        return draw(color, [](QPainter& painter) {
            painter.drawPolygon(
                QPolygonF{{1, 3}, {6, 3}, {8, 5}, {15, 5}, {15, 13}, {1, 13}}
            );
        });
    }

    static QIcon scene(const QColor& color) {
        return draw(color, [](QPainter& painter) {
            painter.drawPolygon(
                QPolygonF{{3, 1.5}, {9.5, 1.5}, {13, 5}, {13, 14.5}, {3, 14.5}}
            );
            painter.drawPolyline(QPolygonF{{9.5, 1.5}, {9.5, 5}, {13, 5}});
            painter.drawLine(QPointF{5.5, 8}, QPointF{10.5, 8});
            painter.drawLine(QPointF{5.5, 11}, QPointF{10.5, 11});
        });
    }

    static QIcon panorama(const QColor& color) {
        return draw(color, [](QPainter& painter) {
            painter.drawRoundedRect(QRectF{1.5, 3.5, 13, 9}, 1, 1);
            painter.drawPolyline(
                QPolygonF{{2, 11}, {6, 7}, {9, 10}, {12, 8}, {14, 10}}
            );
            painter.drawEllipse(QPointF{11, 6}, 1, 1);
        });
    }

    static QIcon model() {
        return draw(modelIconColor, [](QPainter& painter) {
            painter.drawPolygon(
                QPolygonF{
                    {8, 2}, {13.5, 5}, {13.5, 11}, {8, 14}, {2.5, 11}, {2.5, 5}
                }
            );
            painter.drawPolyline(QPolygonF{{2.5, 5}, {8, 8}, {13.5, 5}});
            painter.drawLine(QPointF{8, 8}, QPointF{8, 14});
        });
    }
};
}  // namespace sl::editor
