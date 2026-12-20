#pragma once

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <kcore/io/FileSystem.hh>
#include <memory>
#include <utility>

#include "MainWindow.hh"
#include "project/Project.hh"
#include "project/ProjectAssets.hh"
#include "project/ProjectScenes.hh"
#include "scene/SceneDocument.hh"
#include "scene/SceneFileActions.hh"
#include "scene/SceneSession.hh"
#include "starlight/renderer/lighting/ForwardLighting.hh"

namespace sl::editor::test {

class SceneWindowFixture : public testing::Test {
   protected:
    QTemporaryDir directory;
    kc::FileSystem fs;
    Opt<Project> project;
    SceneSession session{ForwardPointShadowSettings{}.nearPlane};
    std::unique_ptr<ProjectAssets> assets;
    std::unique_ptr<ProjectScenes> scenes;
    std::unique_ptr<SceneDocument> document;
    std::unique_ptr<QSettings> settings;
    std::unique_ptr<MainWindow> window;

    void SetUp() override {
        ASSERT_TRUE(directory.isValid());
        auto created = Project::create(directory.path(), "Demo");
        ASSERT_TRUE(created);
        project = std::move(*created);
        assets = std::make_unique<ProjectAssets>(path("assets"));
        scenes = std::make_unique<ProjectScenes>(
            project->rootDirectory().toStdString()
        );
        scenes->refresh();
        document = std::make_unique<SceneDocument>(
            *project, *scenes, session, SceneSerializer{}
        );
        settings = std::make_unique<QSettings>(
            directory.filePath("editor.ini"), QSettings::IniFormat
        );
        showWindow();
    }

    void showWindow() {
        window = std::make_unique<MainWindow>(
            session, *assets, *document, *scenes, *settings, project->name()
        );
        window->show();
        window->activateWindow();
        QApplication::processEvents();
    }

    kc::Path path(const Str& relative) const {
        return kc::Path::join(project->rootDirectory().toStdString(), relative);
    }

    QString dialogPath(const Str& relative) const {
        return QString::fromStdString(path(relative).str());
    }

    QAction* action(const char* name) const {
        return window->findChild<QAction*>(QString::fromLatin1(name));
    }
};

}  // namespace sl::editor::test
