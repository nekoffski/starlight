#include "RenderExecutor.hh"

#include <chrono>

#include "starlight/renderer/frontend/Renderer.hh"

namespace sl {

RenderExecutor::RenderExecutor(Renderer& renderer)
    : m_queue(std::make_shared<Queue>()), m_runner(renderer, *m_queue) {}

RenderExecutor::~RenderExecutor() { stop(); }

void RenderExecutor::start() { m_runner.start(); }

void RenderExecutor::stop() {
    m_queue->close();
    m_runner.join();
    // Abandon queued replies if the worker was never started.
    while (m_queue->tryPop()) {
    }
}

RendererCommandSubmitter RenderExecutor::createSubmitter() {
    return RendererCommandSubmitter{m_queue};
}

RenderExecutor::DispatcherThread::DispatcherThread(
    Renderer& renderer, Queue& queue
)
    : kc::Thread("RenderExecutor"),
      m_renderer(renderer),
      m_dispatcher(renderer),
      m_queue(queue) {}

void RenderExecutor::DispatcherThread::run() {
    bool frameSlotBusy = false;
    for (;;) {
        if (m_renderer.hasPendingFrames()) {
            const auto commandWait = frameSlotBusy
                                         ? Renderer::frameSlotRetryDelay
                                         : std::chrono::milliseconds{0};
            auto command = m_queue.popFor(commandWait);
            if (command) {
                m_dispatcher.dispatch(std::move(*command));
            } else if (command.error().code() == kc::ErrorCode::queueClosed) {
                break;
            }
        } else {
            auto command = m_queue.pop();
            if (not command) {
                break;
            }
            m_dispatcher.dispatch(std::move(*command));
        }
        frameSlotBusy =
            m_renderer.processPendingFrame() == FrameProgress::slotBusy;
    }
    m_renderer.flushPendingFrames();
}

}  // namespace sl
