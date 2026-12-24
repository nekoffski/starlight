#include "ViewportWidget.hh"

#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QWindow>

#include "EditorRenderResources.hh"
#include "scene/SceneSession.hh"
#include "starlight/app/Application.hh"

namespace sl::editor {
namespace {

constexpr Vec4f viewportClearColor{0.025f, 0.045f, 0.075f, 1.0f};
constexpr f32 wheelDeltaPerStep = 120.0f;
constexpr f32 scrollPixelsPerStep = 48.0f;

}  // namespace

ViewportWidget::ViewportWidget(
    Application& app, const SceneSession& session,
    const EditorRenderResources* resources, QWidget* parent
)
    : QWidget(parent),
      m_app(app),
      m_session(session),
      m_resources(resources),
      m_surface(app.renderer()) {
    setObjectName(QStringLiteral("perspectiveViewport"));
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setAttribute(Qt::WA_NativeWindow);
}

ViewportWidget::~ViewportWidget() {
    if (m_nativeWindow) {
        m_nativeWindow->removeEventFilter(this);
    }
}

void ViewportWidget::drawFrame() {
    if (not isVisible() || size().isEmpty()) {
        return;
    }
    if (windowHandle() != m_nativeWindow) {
        if (m_nativeWindow) {
            m_nativeWindow->removeEventFilter(this);
        }
        m_nativeWindow = windowHandle();
        if (m_nativeWindow) {
            m_nativeWindow->installEventFilter(this);
        }
    }
    const auto target = m_surface.update(*this);
    if (not target) {
        reportError(target.error());
        return;
    }
    if (not *target) {
        return;
    }
    const auto result = m_app.draw(
        (*target)->handle, (*target)->drawableSize, m_session.scene(),
        m_camera.camera(),
        {.clearColor = viewportClearColor,
         .path = m_resources ? m_resources->path() : nullptr,
         .boundingBoxes =
             m_resources
                 ? m_resources->boundingBoxOptions(m_session.selectedEntity())
                 : Opt<BoundingBoxDrawOptions>{}}
    );
    if (not result) {
        reportError(result.error());
    } else if (*result == DrawOutcome::accepted) {
        m_error.clear();
    }
}

bool ViewportWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_nativeWindow && event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        if (const auto retired = m_surface.detach(); not retired) {
            reportError(retired.error());
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_lastPointer = event->position();
        event->accept();
    } else {
        QWidget::mousePressEvent(event);
    }
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    if (not event->buttons().testFlag(Qt::LeftButton)) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const auto movement = event->position() - m_lastPointer;
    m_lastPointer = event->position();
    const Vec2f delta{f32(movement.x()), f32(movement.y())};
    const auto moved = event->modifiers().testFlag(Qt::ShiftModifier)
                           ? m_camera.pan(delta, f32(height()))
                           : m_camera.orbit(delta);
    if (not moved) {
        reportError(moved.error());
    }
    event->accept();
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
    const auto steps = event->pixelDelta().isNull()
                           ? f32(event->angleDelta().y()) / wheelDeltaPerStep
                           : f32(event->pixelDelta().y()) / scrollPixelsPerStep;
    if (const auto zoomed = m_camera.zoom(steps); not zoomed) {
        reportError(zoomed.error());
    }
    event->accept();
}

void ViewportWidget::reportError(const Error& error) {
    const auto message = QString::fromStdString(error.message());
    if (m_error != message) {
        m_error = message;
        log::error("Perspective viewport: {}", error);
    }
}

}  // namespace sl::editor
