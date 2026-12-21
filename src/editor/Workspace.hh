#pragma once

#include <QVariantMap>
#include <QWidget>
#include <functional>

class QMenu;

namespace ads {
class CDockManager;
class CDockWidget;
}  // namespace ads

namespace sl::editor {

class SceneSession;
class ProjectAssets;

class Workspace final : public QWidget {
   public:
    using PanelFactory = std::function<QWidget*(QWidget*)>;

    explicit Workspace(
        SceneSession& session, ProjectAssets& assets,
        const QVariantMap& savedLayout, PanelFactory createPrimaryViewport = {},
        PanelFactory createScenes = {}, PanelFactory createRenderSettings = {},
        QWidget* parent = nullptr
    );

    void addViewport();
    void addPanelActions(QMenu& menu) const;
    void resetLayout();
    QVariantMap saveLayout() const;

   private:
    ads::CDockWidget* makePanel(
        const QString& id, const QString& title, QWidget* content
    );
    ads::CDockWidget* makeViewport(int number);
    void buildDefaultLayout();
    void sizeDefaultLayout();
    bool restoreLayout(const QVariantMap& savedLayout);

    SceneSession& m_session;
    ProjectAssets& m_assets;
    PanelFactory m_createPrimaryViewport;
    PanelFactory m_createScenes;
    PanelFactory m_createRenderSettings;
    ads::CDockManager* m_docks{};
};

}  // namespace sl::editor
