#pragma once

#include <concepts>
#include <expected>
#include <kcore/Concepts.hh>
#include <kcore/Functional.hh>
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

enum class ComponentEdit { add, replace };

template <bool>
class EntityHandle;

class EntityWriter;

class Registry : public std::enable_shared_from_this<Registry>,
                 public kc::NonCopyable,
                 public kc::NonMovable {
    template <bool>
    friend class EntityHandle;
    friend class EntityWriter;

    struct PoolBase {
        virtual ~PoolBase();
        virtual bool contains(u64 id) const = 0;
        virtual void erase(u64 id) = 0;
    };

    template <typename T>
    struct Pool : PoolBase {
        bool contains(u64 id) const override { return values.contains(id); }
        void erase(u64 id) override { values.erase(id); }
        std::map<u64, T> values;
    };

   public:
    static std::shared_ptr<Registry> create();
    explicit Registry(FactoryGuard<Registry>);

    bool isOnEngineThread() const {
        return m_thread == std::this_thread::get_id();
    }
    void expectEngineThread() const;
    Result<void> checkWrite();
    void close();

    template <Component... Types>
    Result<EntityHandle<false>> createEntity(Types... components);

    template <Component T>
    bool hasComponent(const EntityHandle<false>& entity) const;

    template <Component... Types>
    auto entitiesWith(this auto& self);

   private:
    static std::unexpected<Error> componentEditError(ComponentEdit edit);

    Result<u64> reserveId();

    bool contains(u64 id) const;
    void erase(u64 id);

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
    auto& poolForWrite() {
        auto* pool = findPool<T>();
        if (not pool) {
            auto storage = std::make_unique<Pool<T>>();
            pool = std::addressof(storage->values);
            m_pools.emplace(typeid(T), std::move(storage));
        }
        return *pool;
    }

    template <typename T>
    bool add(u64 id, T&& component) {
        auto& pool = poolForWrite<std::remove_cvref_t<T>>();
        return pool.try_emplace(id, std::forward<T>(component)).second;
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

    const std::thread::id m_thread;
    EntityWriter* m_activeWriter{nullptr};
    bool m_closed{false};
    u64 m_lastId{0};
    std::set<u64> m_live;
    std::map<std::type_index, std::unique_ptr<PoolBase>> m_pools;
};

class EntityWriter : public kc::NonCopyable, public kc::NonMovable {
    template <bool>
    friend class EntityHandle;
    friend class Registry;

    struct Change {
        bool present;
        kc::MoveOnlyFunction<void()> publish;
    };

   public:
    template <Component T, typename... Args>
    void add(Args&&... args) {
        if (canStage()) {
            write(T{std::forward<Args>(args)...}, ComponentEdit::add);
        }
    }

    template <Component T>
    void set(const T& component) {
        if (canStage()) {
            write(component, ComponentEdit::replace);
        }
    }

    template <Component T>
    void remove() {
        if (canStage() && contains<T>()) {
            stage(std::map<u64, T>{});
        }
    }

   private:
    explicit EntityWriter(Registry& registry, u64 id);
    ~EntityWriter();

    bool canStage() const;
    Result<void> commit();

    template <Component T>
    bool contains() const {
        const auto change = m_changes.find(typeid(T));
        return change == m_changes.end() ? m_registry.find<T>(m_id) != nullptr
                                         : change->second.present;
    }

    template <typename T>
    void write(T&& component, ComponentEdit edit) {
        if (auto r = details::validateComponent(component); not r) {
            m_error = std::move(r.error());
            return;
        }
        using Value = std::remove_cvref_t<T>;
        if (contains<Value>() == (edit == ComponentEdit::add)) {
            m_error = Registry::componentEditError(edit).error();
            return;
        }

        std::map<u64, Value> staged;
        staged.try_emplace(m_id, std::forward<T>(component));
        stage(std::move(staged));
    }

    template <Component T>
    void stage(std::map<u64, T> staged) {
        auto& pool = m_registry.poolForWrite<T>();
        auto replacement = staged.extract(m_id);
        const bool present = not replacement.empty();
        m_changes.insert_or_assign(
            typeid(T),
            Change{
                .present = present,
                .publish = [&pool, id = m_id,
                            node = std::move(replacement)]() mutable {
                    auto prior = pool.extract(id);
                    if (not node.empty()) {
                        pool.insert(std::move(node));
                    }
                    // Retire old values after every change has been published.
                    node = std::move(prior);
                },
            }
        );
    }

    Registry& m_registry;
    u64 m_id;
    Opt<Error> m_error;
    std::map<std::type_index, Change> m_changes;
    bool m_blocked{false};
};

template <bool readOnly>
class EntityHandle {
    friend class Registry;
    template <bool>
    friend class EntityHandle;

    using RegistryState =
        std::conditional_t<readOnly, const Registry, Registry>;
    enum class Access { read, write };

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

    Result<std::vector<std::type_index>> componentTypes() const {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        std::vector<std::type_index> types;
        for (const auto& [type, pool] : (*registry)->m_pools) {
            if (pool->contains(m_id)) {
                types.push_back(type);
            }
        }
        return types;
    }

    // An absent component returns a null pointer. Invalid entities return an
    // error. The borrow lasts until the component is edited or removed, or
    // the entity or scene is destroyed. Access requires the engine thread.
    template <Component T>
    Result<const T*> find() const {
        const auto registry = liveRegistry();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        return (*registry)->template find<T>(m_id);
    }

    // Requires a live entity with the component attached. The reference has
    // the same lifetime as a pointer returned by find().
    template <Component T>
    const T& get() const {
        const auto component = find<T>();
        log::expect(component);
        log::expect(*component, "Required entity component is missing");
        return **component;
    }

    // Returns a component copy, or an error for an invalid entity or a missing
    // component.
    template <Component T>
    Result<T> read() const {
        const auto component = find<T>();
        if (not component) {
            return Error::unexpected(component.error());
        }
        if (*component) {
            return **component;
        }
        return Error::unexpected(ErrorCode::componentNotFound, "Not attached");
    }

    template <Component T, typename... Args>
        requires(not readOnly)
    Result<void> add(Args&&... args) const {
        const auto registry = liveRegistry<Access::write>();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        T component{std::forward<Args>(args)...};
        if (not(*registry)->contains(m_id)) {
            return Error::unexpected(
                kc::ErrorCode::invalidArgument, "Unknown entity"
            );
        }
        return write(**registry, std::move(component), ComponentEdit::add);
    }

    template <Component T>
        requires(not readOnly)
    Result<void> set(const T& component) const {
        const auto registry = liveRegistry<Access::write>();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        return write(**registry, component, ComponentEdit::replace);
    }

    template <Component T>
        requires(not readOnly)
    Result<bool> remove() const {
        const auto registry = liveRegistry<Access::write>();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        return (*registry)->template remove<T>(m_id);
    }

    Result<void> destroy() const
        requires(not readOnly)
    {
        const auto registry = liveRegistry<Access::write>();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        (*registry)->erase(m_id);
        return {};
    }

    // The callback stages edits synchronously on the engine thread. Reads see
    // committed components until publication. A failed edit or reentrant write
    // aborts the transaction and discards all staged changes.
    template <kc::Callable<void(EntityWriter&)> Callback>
        requires(not readOnly)
    Result<void> transaction(Callback&& callback) const {
        const auto registry = liveRegistry<Access::write>();
        if (not registry) {
            return Error::unexpected(registry.error());
        }
        EntityWriter writer{**registry, m_id};
        std::forward<Callback>(callback)(writer);
        return writer.commit();
    }

   private:
    explicit EntityHandle(std::weak_ptr<RegistryState> registry, u64 id)
        : m_registry(std::move(registry)), m_id(id) {}

    template <typename T>
    Result<void> write(
        Registry& registry, T&& component, ComponentEdit edit
    ) const {
        if (const auto r = details::validateComponent(component); not r) {
            return r;
        }
        const bool written =
            edit == ComponentEdit::add
                ? registry.add(m_id, std::forward<T>(component))
                : registry.replace(m_id, std::forward<T>(component));
        if (not written) {
            return Registry::componentEditError(edit);
        }
        return {};
    }

    template <Access access = Access::read>
    Result<std::shared_ptr<RegistryState>> liveRegistry() const {
        if (auto registry = m_registry.lock()) {
            if constexpr (access == Access::write) {
                if (const auto r = registry->checkWrite(); not r) {
                    return Error::unexpected(r.error());
                }
            } else {
                registry->expectEngineThread();
            }
            if (registry->contains(m_id)) {
                return registry;
            }
        }
        return Error::unexpected(
            kc::ErrorCode::invalidArgument, "Unknown entity"
        );
    }

    std::weak_ptr<RegistryState> m_registry;
    u64 m_id{0};
};

template <Component... Types>
Result<EntityHandle<false>> Registry::createEntity(Types... components) {
    if (const auto r = checkWrite(); not r) {
        return Error::unexpected(r.error());
    }

    Result<void> validation;
    const bool allComponentsValid =
        (static_cast<bool>(
             validation = details::validateComponent(components)
         ) &&
         ...);
    if (not allComponentsValid) {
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
    return Error::unexpected(
        kc::ErrorCode::invalidArgument, "Duplicate component"
    );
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
using EntityWriter = details::EntityWriter;

}  // namespace sl
