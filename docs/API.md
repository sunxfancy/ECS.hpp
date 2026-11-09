# ECS.hpp Public API Reference

This document describes the public surface of `src/ECS.hpp`. Internal helpers used only by macros or by `Table` friends are noted where relevant.

## Macros

### `ENTITY(T, BASE)`

Placed inside a user entity class that publicly inherits `BASE` (`ecs::Entity` or another entity type).

Expands to:

- `using super = BASE;`
- `getComponentManager()` override → returns the entity's owning storage manager
- `static T *create()` → `ecs::CreateEntity<T>()` (current table)
- `static T *create(ecs::Table &tbl)` → `ecs::CreateEntity<T>(tbl)`

The class must still implement `void release() override`. Typical pattern:

```cpp
void release() override { ecs::DestroyEntity(this); }
```

### `COMPONENT(T, name)`

Generates a member function `ecs::ComponentRef<T> name()` that resolves component storage through the entity's owning manager.

### `OPTIONAL_COMPONENT(T, name)`

Generates `ecs::OptionalComponentRef<T> name()`. The optional ref type exists for future optional-component support; it currently only exposes `CM()`.

---

## World / Table

### `class Table`

Owns per-type `ComponentManager` instances (main + staging), defer depth, and pending destroys.

| Member | Description |
| --- | --- |
| `Table()` | Empty world |
| Non-copyable | Copy/assign deleted |
| `~Table()` | Deletes all owned managers and buffers |
| `getOrCreateManager<T>()` | Main storage for entity type `T` |
| `getOrCreateStagingManager<T>()` | Staging storage used while deferred |
| `getManager<T>()` / `getManager(type_index)` | Lookup; `nullptr` if absent |
| `is_deferred()` | `true` when `defer_depth_ > 0` |
| `begin_defer()` / `end_defer()` | Adjust depth; auto-`commit` at 0 |
| `commit()` | Apply pending destroys, publish staging, clear staging |

Entity ids are **table-local**. Comparing ids across tables is meaningless.

### Context helpers

```cpp
Table &default_table();
Table *current();                 // never null; falls back to default_table()
void set_current(Table *t);       // nullptr → default_table()

struct ScopedTable {
  explicit ScopedTable(Table &t);
  ~ScopedTable();                 // restores previous current
};
```

`current` is `thread_local`. Destroying a table that is still bound as `current` on a thread is a caller error.

---

## Entity lifecycle

### `class Entity`

Abstract base for all entity types.

| Field | Meaning |
| --- | --- |
| `id` | Slot index in the owning registry |
| `flags` | Bitset: `kEntityDead`, `kEntityStaging` |
| `generation` | Bumped on destroy; starts at 1 |
| `table` | Owning `Table *` |
| `storage` | Owning `IComponentManager *` |

| Method | Meaning |
| --- | --- |
| `release()` | Pure virtual; user should call `DestroyEntity` |
| `getComponentManager()` | Storage for this entity's concrete type |

### Flags

```cpp
inline constexpr uint32_t kEntityDead = 1;
inline constexpr uint32_t kEntityStaging = 2;
```

### `is_entity_visible(const Entity *e)`

Returns `true` only when `e` is non-null and has neither `kEntityDead` nor `kEntityStaging`. Views use this to skip invisible slots.

### Create

```cpp
template <typename T>
T *CreateEntity();                 // *current()

template <typename T>
T *CreateEntity(Table &table, bool force_main = false);
```

When the table is deferred and `force_main` is false, the entity is allocated in staging and flagged `kEntityStaging`. Otherwise it goes to main storage immediately.

### Destroy

```cpp
void DestroyEntity(Entity *e);
```

- `nullptr` → no-op
- Already dead → no-op
- Always bumps `generation` and sets `kEntityDead` (except early returns above)
- Deferred + main entity → enqueue reclaim for commit
- Deferred + staging entity → cancelled; never published
- Not deferred → immediate `reclaim` (freelist + component slot reset)

---

## Handles

```cpp
struct EntityHandle {
  Table *table = nullptr;
  std::type_index type{typeid(void)};
  uint32_t id = 0;
  uint32_t generation = 0;
};

EntityHandle handle_of(const Entity *e);
Entity *try_get(EntityHandle h);
```

`try_get` returns `nullptr` when:

- `table` is null
- manager / registry missing
- `id` out of range
- generation mismatch
- entity is dead

Deferred `CreateEntity` reserves a main-storage slot marked staging, so
`handle_of(staged)` stays valid across `commit` (same id + generation + address).
Views skip staging-flagged entities until publish clears the flag.

---

## Components

### `ComponentRef<T>`

Returned by `COMPONENT` accessors.

| Operation | Behavior |
| --- | --- |
| `operator*` / `operator->` | Access `ComponentBuffer<T>` slot at `entity->id` |
| Buffer resolution | Via `entity->getComponentManager()` (owning table), **not** `current()` |

Creating a component accessor on first use lazily creates the buffer and may grow it.

### Storage layout (per manager)

- `registy` — `RegistryComponentBuffer<T>` holding entity objects (`std::deque<T>`)
- `components` — map of `type_index` → `ComponentBuffer<U>`
- Parent manager links wire inheritance so base Views walk subclass registries.
Creating a subclass entity (or publishing one from staging) recursively
ensures the super registry/component buffers exist and are linked, so
`View<Base>` works even when no base-typed entity was created first.

---

## Views

```cpp
template <typename B, typename... Ts>
class View {
  View();                      // *current(), begins defer
  explicit View(Table &table); // begins defer on that table
  ~View();                     // end_defer → maybe commit
  ViewIterator<B, Ts...> begin();
  ViewIterator<B, Ts...> end();
};
```

Non-copyable. Range-for friendly:

```cpp
for (auto [pos, vel] : ecs::View<Node, Node::Position, Node::Velocity>(table))
  pos->x += vel->dx;
```

`operator*` on the iterator yields `std::tuple<Ts *...>` (components only). Use
`entity()` for `B*` or `row()` for `std::tuple<B *, Ts *...>`. Dead and staging
entities are skipped.

---

## Defer API

```cpp
void begin_defer();
void begin_defer(Table &t);
void end_defer();
void end_defer(Table &t);
void commit();
void commit(Table &t);

struct ScopedDefer {
  ScopedDefer();                 // current table
  explicit ScopedDefer(Table &t);
  ~ScopedDefer();                // end_defer
};
```

Nesting shares one depth counter per table. Only the outermost exit auto-commits. `commit()` may flush early while depth stays open.

### Commit order

1. Apply pending main-storage destroys (freelist reclaim)
2. Publish staging entities into main (preserving generation; clearing staging flags)
3. Delete staging managers

---

## Type relationships

```
Table
├── managers_[type]          // published ComponentManager<T>
│   ├── registy              // RegistryComponentBuffer<T>
│   ├── components[...]      // ComponentBuffer<U>
│   └── parent → super mgr   // same Table only
├── staging_managers_[type]
└── pending_destroys_ / defer_depth_
```

`CreateEntity` / `View` / `DestroyEntity` always operate on a concrete `Table` (explicit or current).

## Query alignment and failed record construction

A `View<B, ...>` visits B and its descendants only. It neither visits nor prepares
components for B's siblings. Parent component-buffer links may still be created
to maintain inheritance metadata. Entity-only Views obey the same subtree boundary.
Entity and component columns use one concrete-registry slot cursor; each component
buffer is bound from that registry's Manager once per type transition. Component
initialization order does not define query order or row identity. Standalone
component-buffer iteration is also bounded by its starting subtree.

Registry storage owns raw slots and a separate constructed-object bitmap. This
bitmap describes C++ object lifetime; entity dead/staging flags still describe
visibility. A destroyed record may remain constructed until reuse or Table teardown.
If replacement construction throws, the old record has already been destroyed:
this is a basic exception guarantee, not restoration of the old entity. The empty
slot is excluded by `getEntity`, `entity_at`, raw entity iterators and Views. Its
retired generation remains with the reusable slot, so failed attempts and a later
successful retry cannot revive an old Handle. Table destruction skips empty slots.
Fresh-construction failure does not publish a record.

Call construction, destruction and queries on the owning Table thread. Entity
record constructors/destructors must not structurally reenter the same registry.
Component construction during View preparation retains its existing callback and
exception-retry behavior. No locks are taken around user constructors. Borrowed
record/component addresses remain tied to their owning slot; use Handles across
structural mutations and frames.

Registry containers are private lifetime-managed storage. Consumers should use
`IRegistryComponentBuffer` access/iteration rather than directly indexing a deque
of entity objects. Raw slot stride remains `sizeof(T)`; the lifetime bitmap adds
one bit per reserved slot, and freelist entries retain an id and generation.
These internal layout changes require all header consumers to rebuild together.

## Compiled container ownership

Standalone users remain header-only. Engine consumers may define
`EVE_ECS_EXTERN_CONTAINERS` to import common map instantiations from a compiled
owner. All consumers and that owner must use the same setting; the owner explicitly
instantiates the declared map types. Windows shared consumers additionally import
the EntityHandle vector when `EVENGINE_MODULE_DLL` is set. This changes code
ownership only; Table, handle lifetime and iteration contracts are unchanged.

## Table lifetime witnesses

`Table::lifetime()` returns a copyable `TableLifetime` weak witness. It does not
retain the world. `isAlive()` becomes false at the start of Table destruction,
before entity/component teardown. `sameOwner()` compares bound incarnation
identities even after expiry; an unbound witness matches nothing. A Table
constructed at the same address has a different identity. Check the witness
before accessing a saved Table pointer or resolving an EntityHandle.

All observation and Table access must occur on the Table owner thread; this is
not a concurrent destruction guard. Table construction performs one control-block
allocation and can throw `std::bad_alloc`. Obtaining, copying and observing a
witness do not allocate. EntityHandle itself retains its existing borrowed-world
contract; a handle alone is not safe after its Table has been destroyed.
