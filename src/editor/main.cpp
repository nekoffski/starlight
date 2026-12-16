#include <QApplication>
#include <QSettings>
#include <memory>
#include <utility>

#include "EditorSession.hh"
#include "EditorTheme.hh"
#include "launcher/LauncherDialog.hh"
#include "launcher/RecentProjects.hh"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Starlight"));
    app.setApplicationName(QStringLiteral("starlight-editor"));
    app.setApplicationDisplayName(QStringLiteral("Starlight Editor"));
    sl::editor::applyEditorTheme(app);
    sl::log::init({.level = sl::log::Level::info});

    QSettings settings;
    sl::editor::RecentProjects recents{settings};
    sl::Opt<sl::editor::EditorSession> editor;
    auto launcher = std::make_unique<sl::editor::LauncherDialog>(recents);
    QObject::connect(
        launcher.get(), &QDialog::finished, &app,
        [&] {
            auto project = launcher->takeSelectedProject();
            launcher.release()->deleteLater();
            if (project) {
                editor.emplace(std::move(*project), settings);
            } else {
                app.quit();
            }
        },
        Qt::SingleShotConnection
    );
    launcher->show();
    return app.exec();
}
