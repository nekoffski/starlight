#include <QApplication>
#include <QColor>
#include <QPalette>

#include "MainWindow.hh"

namespace {

void applyEditorPalette(QApplication& app) {
    app.setStyle(QStringLiteral("Fusion"));
    auto palette = app.palette();
    const QColor text{0xe0e3e7};
    palette.setColor(QPalette::Window, QColor{0x272a30});
    palette.setColor(QPalette::Base, QColor{0x202329});
    palette.setColor(QPalette::AlternateBase, QColor{0x292d34});
    palette.setColor(QPalette::Button, QColor{0x30353d});
    palette.setColor(QPalette::Mid, QColor{0x363c45});
    palette.setColor(QPalette::Shadow, QColor{0x171a1f});
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Highlight, QColor{0x376b98});
    palette.setColor(QPalette::HighlightedText, QColor{0xffffff});
    app.setPalette(palette);
}

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Starlight"));
    app.setApplicationName(QStringLiteral("starlight-editor"));
    app.setApplicationDisplayName(QStringLiteral("Starlight Editor"));
    applyEditorPalette(app);

    sl::editor::MainWindow window;
    window.show();
    return app.exec();
}
