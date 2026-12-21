#pragma once

#include <QWidget>

#include "starlight/core/Error.hh"

class QLabel;
class QPushButton;

namespace sl::editor {

class SceneSession;
class ProjectAssets;

class SkyWidget final : public QWidget {
   public:
    explicit SkyWidget(
        SceneSession& session, ProjectAssets& assets, QWidget* parent = nullptr
    );

   protected:
    void resizeEvent(QResizeEvent* event) override;

   private:
    void refresh();
    void elideSource();
    void choose();
    void report(const Result<void>& result);

    SceneSession& m_session;
    ProjectAssets& m_assets;
    QLabel* m_source;
    QLabel* m_error;
    QPushButton* m_choose;
    QPushButton* m_clear;
};

}  // namespace sl::editor
