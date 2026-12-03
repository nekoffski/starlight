#include "Registry.hh"

#include <limits>

namespace sl::details {

std::unexpected<Error> invalidEntityOperation(const char* message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, message);
}

Registry::PoolBase::~PoolBase() = default;

std::shared_ptr<Registry> Registry::create() {
    return std::make_shared<Registry>(FactoryGuard<Registry>{});
}

Registry::Registry(FactoryGuard<Registry>)
    : m_thread(std::this_thread::get_id()) {}

void Registry::expectEngineThread() const {
    log::expect(
        m_thread == std::this_thread::get_id(),
        "ECS access requires the owning engine thread"
    );
}

Result<u64> Registry::reserveId() {
    expectEngineThread();
    if (m_lastId == std::numeric_limits<u64>::max()) {
        return invalidEntityOperation("Entity IDs exhausted");
    }
    return ++m_lastId;
}

bool Registry::contains(u64 id) const { return m_live.contains(id); }

void Registry::erase(u64 id) {
    m_live.erase(id);
    for (const auto& entry : m_pools) {
        entry.second->erase(id);
    }
}

}  // namespace sl::details
