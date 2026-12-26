#include "ViewportWidget.hh"

#include <QApplication>
#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QWindow>

#include "EditorRenderResources.hh"
#include "ViewportPicker.hh"
#include "scene/SceneSession.hh"
#include "starlight/app/Application.hh"

namespace sl::editor {
namespace {

constexpr Vec4f viewportClearColor{0.025f, 0.045f, 0.075f, 1.0f};
constexpr f32 wheelDeltaPerStep = 120.0f;
constexpr f32 scrollPixelsPerStep = 48.0f;

}  // namespace

ViewportWidget::ViewportWidget(
    Application& app, SceneSession& session,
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
    const auto& surface = *target;
    if (not surface) {
        return;
    }

    const auto path = m_resources ? m_resources->path() : nullptr;
    Opt<BoundingBoxDrawOptions> boundingBoxes;
    if (m_resources) {
        boundingBoxes =
            m_resources->boundingBoxOptions(m_session.selectedEntity());
    }
    const auto result = m_app.draw(
        surface->handle, surface->drawableSize, m_session.scene(),
        m_camera.camera(),
        {.clearColor = viewportClearColor,
         .path = path,
         .boundingBoxes = boundingBoxes}
    );
    if (not result) {
        reportError(result.error());
    } else if (*result == DrawOutcome::accepted) {
        m_error.clear();
    }
}

bool ViewportWidget::event(QEvent* event) {
    switch (event->type()) {
        case QEvent::Hide:
        case QEvent::WindowDeactivate:
        case QEvent::UngrabMouse:
            m_gesture.reset();
            break;
        case QEvent::KeyPress:
            if (m_gesture) {
                m_gesture->canSelect = false;
            }
            break;
        default:
            break;
    }
    return QWidget::event(event);
}

bool ViewportWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_nativeWindow && event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        m_gesture.reset();
        if (const auto retired = m_surface.detach(); not retired) {
            reportError(retired.error());
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        if (m_gesture) {
            m_gesture->canSelect = false;
        }
        QWidget::mousePressEvent(event);
        return;
    }
    const bool plainPress = event->modifiers() == Qt::NoModifier &&
                            event->buttons() == Qt::LeftButton;
    m_gesture = Gesture{
        .last = event->position(),
        .revision = m_session.revision(),
        .canSelect = plainPress,
    };
    event->accept();
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    if (not m_gesture || not event->buttons().testFlag(Qt::LeftButton)) {
        m_gesture.reset();
        QWidget::mouseMoveEvent(event);
        return;
    }

    auto& gesture = *m_gesture;
    if (event->modifiers() != Qt::NoModifier ||
        event->buttons() != Qt::LeftButton) {
        gesture.canSelect = false;
    }
    // Keep the original press as the anchor until the drag threshold is
    // crossed.
    const auto movement = event->position() - gesture.last;
    event->accept();
    const bool belowThreshold =
        movement.manhattanLength() < QApplication::startDragDistance();
    if (not gesture.dragging && belowThreshold) {
        return;
    }
    gesture.dragging = true;
    gesture.last = event->position();
    const Vec2f delta{f32(movement.x()), f32(movement.y())};
    const bool pan = event->modifiers().testFlag(Qt::ShiftModifier);
    const auto moved =
        pan ? m_camera.pan(delta, f32(height())) : m_camera.orbit(delta);
    if (not moved) {
        reportError(moved.error());
    }
}

void ViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || not m_gesture) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const auto gesture = *m_gesture;
    m_gesture.reset();
    event->accept();

    const auto position = event->position();
    const auto distance = (position - gesture.last).manhattanLength();
    const bool withinClickDistance =
        distance < QApplication::startDragDistance();
    const bool plainRelease = event->buttons() == Qt::NoButton &&
                              event->modifiers() == Qt::NoModifier;
    const bool click = gesture.canSelect && not gesture.dragging &&
                       plainRelease && withinClickDistance;
    if (not click || gesture.revision != m_session.revision()) {
        return;
    }
    if (size().isEmpty() || not QRectF(rect()).contains(position)) {
        return;
    }

    const Vec2f normalizedPosition{
        f32(position.x() / width()), f32(position.y() / height())
    };
    const auto pixels = size() * devicePixelRatioF();
    const Vec2u drawableSize{u32(pixels.width()), u32(pixels.height())};
    const auto segment = m_camera.pickSegment(normalizedPosition, drawableSize);
    if (not segment) {
        reportError(segment.error());
        return;
    }
    if (const auto selected = ViewportPicker::selectAt(m_session, *segment);
        not selected) {
        reportError(selected.error());
    }
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
    if (m_gesture) {
        m_gesture->canSelect = false;
    }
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
