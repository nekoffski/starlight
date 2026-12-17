#pragma once

#include <QIcon>
#include <QPainter>
#include <QPixmap>

namespace sl::editor {

// Draw in a 16 px square with a high-resolution backing for scaled displays.
inline QIcon workspaceIcon(const QColor& color, auto draw) {
    QPixmap icon(32, 32);
    icon.setDevicePixelRatio(2);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(
        QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    draw(painter);
    painter.end();
    return QIcon(icon);
}

}  // namespace sl::editor
