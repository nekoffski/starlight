#include "RenderExecutor.hh"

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
    for (;;) {
        const bool framesPending = m_renderer.hasPendingFrames();
        // Check closure before a nonblocking pop to account for a final push.
        const bool queueClosed = framesPending && m_queue.closed();
        auto command = framesPending ? m_queue.tryPop() : m_queue.pop();
        if (command) {
            m_dispatcher.dispatch(std::move(*command));
        } else if (queueClosed || not framesPending) {
            break;
        }
        m_renderer.tick();
    }
    m_renderer.flush();
}

}  // namespace sl
