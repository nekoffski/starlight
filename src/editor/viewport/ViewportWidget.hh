#pragma once

#include <QPointF>
#include <QPointer>
#include <QWidget>

#include "MetalViewportSurface.hh"
#include "ViewportCamera.hh"

class QWindow;

namespace sl {
class Application;
}  // namespace sl

namespace sl::editor {

class SceneSession;
class EditorRenderResources;

class ViewportWidget final : public QWidget {
   public:
    // When rendering resources are available, the session keeps them alive
    // until the viewport is destroyed.
    ViewportWidget(
        Application& app, SceneSession& session,
        const EditorRenderResources* resources, QWidget* parent
    );
    ~ViewportWidget() override;

    void drawFrame();

   protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

   private:
    void reportError(const Error& error);

    Application& m_app;
    SceneSession& m_session;
    const EditorRenderResources* m_resources;
    MetalViewportSurface m_surface;
    ViewportCamera m_camera;
    QPointer<QWindow> m_nativeWindow;
    struct Gesture {
        QPointF last;
        u64 revision;
        bool canSelect;
        bool dragging{false};
    };
    Opt<Gesture> m_gesture;
    QString m_error;
};

}  // namespace sl::editor
