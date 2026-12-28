#include "ViewportWidget.hh"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPlatformSurfaceEvent>
#include <QWindow>

#include "EditorRenderResources.hh"
#include "GizmoToolbar.hh"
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
      m_surface(app.renderer()),
      m_gizmo(session) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setObjectName(QStringLiteral("perspectiveViewport"));
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    setAttribute(Qt::WA_NativeWindow);

    connect(
        &session, &SceneSession::focusRequested, this, [this](Vec3f position) {
            const auto centered = m_camera.centerOn(position);
            if (not centered) {
                reportError(centered.error());
            }
        }
    );
}

void ViewportWidget::bindToolbar(GizmoToolbar& toolbar) {
    m_toolbar = &toolbar;
    toolbar.setEnabled(m_resources && m_resources->hasGizmo());

    connect(&toolbar, &GizmoToolbar::modeChanged, this, [this](GizmoMode mode) {
        m_gizmo.setMode(mode);
    });
    connect(
        &toolbar, &GizmoToolbar::spaceChanged, this,
        [this](GizmoSpace space) { m_gizmo.setSpace(space); }
    );
}

void ViewportWidget::cancelGesture() {
    m_gesture.reset();
    m_gizmo.cancel();
    if (m_toolbar) {
        m_toolbar->setEnabled(m_resources && m_resources->hasGizmo());
    }
}

ViewportWidget::~ViewportWidget() {
    cancelGesture();
    if (m_nativeWindow) {
        m_nativeWindow->removeEventFilter(this);
    }
}

void ViewportWidget::drawFrame() {
    if (not isVisible() || size().isEmpty()) {
        return;
    }
    if (windowHandle() != m_nativeWindow) {
        cancelGesture();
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

    auto path = m_resources ? m_resources->path() : nullptr;
    if (m_resources && m_resources->hasGizmo()) {
        const auto view = m_camera.projection(
            {f32(width()), f32(height())}, surface->drawableSize
        );
        if (view) {
            const bool wasCaptured = m_gizmo.captured();
            m_gizmo.checkProjection(*view);
            if (wasCaptured && not m_gizmo.captured()) {
                cancelGesture();
            }
            path = m_resources->gizmoPath(m_gizmo.layout(*view));
        }
    }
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
        case QEvent::Leave:
            m_gizmo.leave();
            break;
        case QEvent::FocusOut:
        case QEvent::Resize:
        case QEvent::DevicePixelRatioChange:
        case QEvent::Hide:
        case QEvent::WindowDeactivate:
        case QEvent::UngrabMouse:
            cancelGesture();
            break;
        case QEvent::KeyPress: {
            const auto key = static_cast<QKeyEvent*>(event)->key();
            if (m_gizmo.captured() && key == Qt::Key_Escape) {
                cancelGesture();
                return true;
            }
            if (m_gesture) {
                m_gesture->canSelect = false;
            }
            break;
        }
        default:
            break;
    }
    return QWidget::event(event);
}

bool ViewportWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_nativeWindow && event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
        cancelGesture();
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
    if (m_gizmo.captured()) {
        return;
    }
    if (plainPress && m_resources && m_resources->hasGizmo()) {
        setFocus(Qt::MouseFocusReason);
        const auto view = currentProjection();
        const auto point = event->position();
        const Vec2f pressPosition{f32(point.x()), f32(point.y())};
        if (view && m_gizmo.press(*view, pressPosition)) {
            if (m_toolbar && m_gizmo.captured()) {
                m_toolbar->setEnabled(false);
            }
            event->accept();
            return;
        }
    }

    m_gesture = Gesture{
        .last = event->position(),
        .revision = m_session.revision(),
        .canSelect = plainPress,
        .doubleClick = event->type() == QEvent::MouseButtonDblClick,
    };
    event->accept();
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    if (not m_gesture && m_resources && m_resources->hasGizmo()) {
        const bool active = m_gizmo.captured();
        const auto view = currentProjection();
        const bool lostButton =
            active && not event->buttons().testFlag(Qt::LeftButton);
        if (not view || lostButton) {
            cancelGesture();
        } else {
            m_gizmo.move(
                *view, {f32(event->position().x()), f32(event->position().y())},
                f32(QApplication::startDragDistance())
            );
        }
        if (active) {
            if (not m_gizmo.captured()) {
                cancelGesture();
            }
            event->accept();
            return;
        }
    }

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
    if (m_gizmo.captured() && event->button() == Qt::LeftButton) {
        const auto view = currentProjection();
        if (view) {
            m_gizmo.release(
                *view, {f32(event->position().x()), f32(event->position().y())},
                f32(QApplication::startDragDistance())
            );
        }
        cancelGesture();
        event->accept();
        return;
    }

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

    const auto projection = currentProjection();
    if (not projection) {
        return;
    }
    const auto segment =
        projection->pickSegment({f32(position.x()), f32(position.y())});
    if (not segment) {
        reportError(segment.error());
        return;
    }
    if (const auto selected = ViewportPicker::selectAt(m_session, *segment);
        not selected) {
        reportError(selected.error());
    } else if (gesture.doubleClick) {
        m_session.focusSelection();
    }
}

Opt<ViewportProjection> ViewportWidget::currentProjection() const {
    const auto pixels = size() * devicePixelRatioF();
    const auto projection = m_camera.projection(
        {f32(width()), f32(height())},
        {u32(pixels.width()), u32(pixels.height())}
    );
    if (not projection) {
        return {};
    }
    return *projection;
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
    if (m_gizmo.captured()) {
        event->accept();
        return;
    }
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
