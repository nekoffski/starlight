#pragma once

#include <QColor>

class QApplication;

namespace sl::editor {

inline const QColor modelIconColor{0xffad55};

void applyEditorTheme(QApplication& app);

}  // namespace sl::editor
