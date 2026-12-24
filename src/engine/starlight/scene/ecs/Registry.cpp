#include "Registry.hh"

#include <limits>

namespace sl::details {

std::unexpected<Error> Registry::componentEditError(ComponentEdit edit) {
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, edit == ComponentEdit::add
                                            ? "Entity already has the component"
                                            : "Entity is missing the component"
    );
}

Registry::PoolBase::~PoolBase() = default;

std::shared_ptr<Registry> Registry::create() {
    return std::make_shared<Registry>(FactoryGuard<Registry>{});
}

Registry::Registry(FactoryGuard<Registry>)
    : m_thread(std::this_thread::get_id()) {}

void Registry::expectEngineThread() const {
    log::expect(
        isOnEngineThread(), "ECS access requires the owning engine thread"
    );
}

Result<void> Registry::checkWrite() {
    expectEngineThread();
    if (m_activeWriter) {
        m_activeWriter->m_blocked = true;
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Direct writes during an entity transaction"
        );
    }
    if (m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Scene has closed"
        );
    }
    return {};
}

void Registry::close() {
    expectEngineThread();
    m_closed = true;
}

Result<u64> Registry::reserveId() {
    if (m_lastId == std::numeric_limits<u64>::max()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Entity IDs exhausted"
        );
    }
    return ++m_lastId;
}

bool Registry::contains(u64 id) const {
    return not m_closed && m_live.contains(id);
}

void Registry::erase(u64 id) {
    m_live.erase(id);
    for (const auto& entry : m_pools) {
        entry.second->erase(id);
    }
}

EntityWriter::EntityWriter(Registry& registry, u64 id)
    : m_registry(registry), m_id(id) {
    m_registry.m_activeWriter = this;
}

EntityWriter::~EntityWriter() { m_registry.m_activeWriter = nullptr; }

bool EntityWriter::canStage() const {
    m_registry.expectEngineThread();
    return not m_error && not m_blocked && not m_registry.m_closed;
}

Result<void> EntityWriter::commit() {
    if (m_error) {
        return Error::unexpected(*m_error);
    }
    if (m_blocked) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Entity transaction attempted a reentrant write"
        );
    }
    if (m_registry.m_closed) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Scene closed during an entity transaction"
        );
    }

    // Complete additions after explicit edits so authored components take
    // precedence.
    for (auto& entry : m_changes) {
        if (entry.second.completeAddition) {
            entry.second.completeAddition(*this);
        }
    }

    if (m_error) {
        return Error::unexpected(*m_error);
    }
    if (not canStage()) {
        return Error::unexpected(
            kc::ErrorCode::invalidArgument,
            "Component completion invalidated the transaction"
        );
    }

    for (auto& entry : m_changes) {
        entry.second.publish();
    }
    return {};
}

}  // namespace sl::details
