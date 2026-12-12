#pragma once

#include <QVariantMap>
#include <QWidget>

class QMenu;

namespace ads {
class CDockManager;
class CDockWidget;
}  // namespace ads

namespace sl::editor {

class Workspace final : public QWidget {
   public:
    explicit Workspace(
        const QVariantMap& savedLayout, QWidget* parent = nullptr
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

    ads::CDockManager* m_docks{};
};

}  // namespace sl::editor
