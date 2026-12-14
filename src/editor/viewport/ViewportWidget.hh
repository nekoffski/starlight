#pragma once

#include <QPointF>
#include <QPointer>
#include <QWidget>

#include "MetalViewportSurface.hh"
#include "ViewportCamera.hh"

class QWindow;

namespace sl {
class Application;
class RenderPath;
class Scene;
}  // namespace sl

namespace sl::editor {

class ViewportWidget final : public QWidget {
   public:
    ViewportWidget(
        Application& app, const Scene& scene,
        std::shared_ptr<const RenderPath> path, QWidget* parent
    );
    ~ViewportWidget() override;

    void drawFrame();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

   private:
    void reportError(const Error& error);

    Application& m_app;
    const Scene& m_scene;
    std::shared_ptr<const RenderPath> m_path;
    MetalViewportSurface m_surface;
    ViewportCamera m_camera;
    QPointer<QWindow> m_nativeWindow;
    QPointF m_lastPointer;
    QString m_error;
};

}  // namespace sl::editor
