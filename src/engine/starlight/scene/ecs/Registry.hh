#pragma once

#include <concepts>
#include <kcore/Concepts.hh>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

#include "starlight/core/Error.hh"

namespace sl {
namespace details {

template <typename T>
concept Component = std::copyable<T> && std::same_as<T, std::remove_cvref_t<T>>;

inline Result<void> validateComponent(const Component auto&) { return {}; }

inline auto invalidEntityOperation(const char* message) {
    return Error::unexpected(kc::ErrorCode::invalidArgument, message);
}

template <bool>
class EntityHandle;

class Registry : public std::enable_shared_from_this<Registry>,
                 public kc::NonCopyable,
                 public kc::NonMovable {
    template <bool>
    friend class EntityHandle;

    struct PoolBase {
        virtual ~PoolBase() = default;
        virtual void erase(u64 id) = 0;
    };

    template <typename T>
    struct Pool : PoolBase {
        void erase(u64 id) override { values.erase(id); }
        std::map<u64, T> values;
    };

   public:
    static auto create() {
        return std::make_shared<Registry>(FactoryGuard<Registry>{});
    }
    explicit Registry(FactoryGuard<Registry>) {}

    void expectEngineThread() const {
        log::expect(
            m_thread == std::this_thread::get_id(),
            "ECS access requires the owning engine thread"
        );
    }

    Result<u64> reserveId() {
        expectEngineThread();
        if (m_lastId == std::numeric_limits<u64>::max()) {
            return invalidEntityOperation("Entity IDs exhausted");
        }
        return ++m_lastId;
    }

    template <Component... Types>
    Result<EntityHandle<false>> createEntity(Types... components);

    template <Component T>
    bool hasComponent(const EntityHandle<false>& entity) const;

    template <Component... Types>
    auto entitiesWith(this auto& self);

   private:
    bool contains(u64 id) const { return m_live.contains(id); }

    void erase(u64 id) {
        m_live.erase(id);
        for (const auto& entry : m_pools) {
            entry.second->erase(id);
        }
    }

    template <typename T>
    const T* find(u64 id) const {
        const auto* pool = findPool<T>();
        if (not pool) {
            return nullptr;
        }
        const auto entry = pool->find(id);
        return entry == pool->end() ? nullptr : std::addressof(entry->second);
    }

    template <typename T>
    bool add(u64 id, T&& component) {
        using Value = std::remove_cvref_t<T>;
        auto* pool = findPool<Value>();
        if (not pool) {
            auto storage = std::make_unique<Pool<Value>>();
            pool = std::addressof(storage->values);
            m_pools.emplace(typeid(Value), std::move(storage));
        }
        return pool->try_emplace(id, std::forward<T>(component)).second;
    }

    template <typename T>
    bool replace(u64 id, T&& component) {
        using Value = std::remove_cvref_t<T>;
        auto* pool = findPool<Value>();
        if (not pool) {
            return false;
        }
        const auto entry = pool->find(id);
        if (entry == pool->end()) {
            return false;
        }
        if constexpr (std::is_nothrow_assignable_v<Value&, T&&>) {
            entry->second = std::forward<T>(component);
        } else {
            // Construct the replacement before changing the live pool.
            std::map<u64, Value> staged;
            staged.try_emplace(id, std::forward<T>(component));
            auto prior = pool->extract(entry);
            pool->insert(staged.extract(id));
        }
        return true;
    }

    template <typename T>
    bool remove(u64 id) {
        auto* pool = findPool<T>();
        return pool && pool->erase(id) != 0;
    }

    template <typename T>
    auto* findPool(this auto& self) {
        using Value = std::remove_cvref_t<T>;
        const auto entry = self.m_pools.find(typeid(Value));
        auto* pool = entry == self.m_pools.end()
                         ? nullptr
                         : static_cast<Pool<Value>*>(entry->second.get());
        return pool ? &std::forward_like<decltype(self)>(pool->values)
                    : nullptr;
    }

    const std::thread::id m_thread{std::this_thread::get_id()};
    u64 m_lastId{0};
    std::set<u64> m_live;
    std::map<std::type_index, std::unique_ptr<PoolBase>> m_pools;
};

template <bool readOnly>
class EntityHandle {
    friend class Registry;
    template <bool>
    friend class EntityHandle;

    using RegistryState =
        std::conditional_t<readOnly, const Registry, Registry>;
    enum class Edit { add, replace };

   public:
    EntityHandle() = default;

    template <bool otherReadOnly>
    bool operator==(const EntityHandle<otherReadOnly>& other) const {
        return m_id == other.m_id &&
               not m_registry.owner_before(other.m_registry) &&
               not other.m_registry.owner_before(m_registry);
    }

    EntityHandle<true> asReadOnly() const
        requires(not readOnly)
    {
        return EntityHandle<true>{m_registry, m_id};
    }

    template <Component T>
    Result<T> read() const {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        if (const auto* component = (*registry)->template find<T>(m_id)) {
            return *component;
        }
        return Error::unexpected(ErrorCode::componentNotFound, "Not attached");
    }

    template <Component T, typename... Args>
        requires(not readOnly)
    Result<void> add(Args&&... args) const {
        return write(T{std::forward<Args>(args)...}, Edit::add);
    }

    template <Component T>
        requires(not readOnly)
    Result<void> set(const T& component) const {
        return write(component, Edit::replace);
    }

    template <Component T>
        requires(not readOnly)
    Result<bool> remove() const {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        return (*registry)->template remove<T>(m_id);
    }

    Result<void> destroy() const
        requires(not readOnly)
    {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        (*registry)->erase(m_id);
        return {};
    }

   private:
    explicit EntityHandle(std::weak_ptr<RegistryState> registry, u64 id)
        : m_registry(std::move(registry)), m_id(id) {}

    template <typename T>
    Result<void> write(T&& component, Edit edit) const {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        if (const auto r = details::validateComponent(component); not r) {
            return r;
        }
        const bool adding = edit == Edit::add;
        const bool written =
            adding ? (*registry)->add(m_id, std::forward<T>(component))
                   : (*registry)->replace(m_id, std::forward<T>(component));
        if (not written) {
            return invalidEntityOperation(
                adding ? "Entity already has the component"
                       : "Entity is missing the component"
            );
        }
        return {};
    }

    Result<std::shared_ptr<RegistryState>> liveRegistry() const {
        if (auto registry = m_registry.lock()) {
            registry->expectEngineThread();
            if (registry->contains(m_id)) {
                return registry;
            }
        }
        return invalidEntityOperation("Unknown entity");
    }

    std::weak_ptr<RegistryState> m_registry;
    u64 m_id{0};
};

template <Component... Types>
Result<EntityHandle<false>> Registry::createEntity(Types... components) {
    Result<void> validation;
    if (not(bool(validation = details::validateComponent(components)) && ...)) {
        return Error::unexpected(validation.error());
    }
    const auto id = reserveId();
    if (not id) {
        return Error::unexpected(id.error());
    }

    try {
        if ((add(*id, std::move(components)) && ...)) {
            m_live.insert(*id);
            return EntityHandle<false>{weak_from_this(), *id};
        }
    } catch (...) {
        erase(*id);
        throw;
    }
    erase(*id);
    return invalidEntityOperation("Duplicate component");
}

template <Component T>
bool Registry::hasComponent(const EntityHandle<false>& entity) const {
    expectEngineThread();
    const auto owner = weak_from_this();
    return not owner.owner_before(entity.m_registry) &&
           not entity.m_registry.owner_before(owner) && find<T>(entity.m_id);
}

template <Component... Types>
auto Registry::entitiesWith(this auto& self) {
    self.expectEngineThread();
    using Handle =
        EntityHandle<std::is_const_v<std::remove_reference_t<decltype(self)>>>;
    std::vector<Handle> entities;
    const auto owner = self.weak_from_this();
    const auto collect = [&](const auto*... pools) {
        if ((not pools || ...)) {
            return;
        }
        for (const auto id : self.m_live) {
            if ((pools->contains(id) && ...)) {
                entities.push_back(Handle{owner, id});
            }
        }
    };
    collect(self.template findPool<Types>()...);
    return entities;
}

}  // namespace details

using Entity = details::EntityHandle<false>;
using EntityView = details::EntityHandle<true>;

}  // namespace sl
