#pragma once

#include <QColor>

#include "starlight/math/Math.hh"

class QApplication;

namespace sl::editor {

inline const QColor modelIconColor{0xffad55};
inline const Vec4f boundingBoxColor{0.35f, 0.65f, 0.95f, 1.0f};
inline const Vec4f selectedBoundingBoxColor{1.0f, 0.65f, 0.2f, 1.0f};

void applyEditorTheme(QApplication& app);

}  // namespace sl::editor
