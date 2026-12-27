#include <ECS.hpp>

#include <iostream>
#include <memory>
#include <type_traits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
class Root : public ecs::Entity {
public:
    ENTITY(Root, ecs::Entity)
    void release() override { ecs::DestroyEntity(this); }
};
class Left : public Root {
public:
    ENTITY(Left, Root)
};
class Leaf : public Left {
public:
    ENTITY(Leaf, Left)
};
class Right : public Root {
public:
    ENTITY(Right, Root)
};
struct Value {
    int owner = 0;
};
struct Explicit {
    explicit Explicit(int input) : owner(input) {}
    int owner;
};
template <typename T, typename C = Value>
int count(ecs::Table& table) {
    int result = 0;
    for (auto row : ecs::View<T, C>(table)) {
        (void)row;
        require(++result < 100, "query did not terminate within its subtree");
    }
    return result;
}
void scope() {
    for (bool reverse : {false, true}) {
        ecs::Table table;
        Root::create(table);
        if (reverse) {
            Right::create(table);
            Leaf::create(table);
        } else {
            Leaf::create(table);
            Right::create(table);
        }
        Left::create(table);
        require(count<Left>(table) == 2, "subtype query escaped its subtree");
        require(count<Leaf>(table) == 1, "leaf query escaped its subtree");
        require(count<Right>(table) == 1, "sibling query escaped its subtree");
        require(table.getOrCreateManager<Root>().getComponentBuffer<Value>() != nullptr,
                "parent component link missing");
        require(count<Root>(table) == 4, "base query missed descendants");
        int entities = 0;
        for (auto it = ecs::View<Left>(table).begin(); it != ecs::View<Left>(table).end(); ++it) {
            require(dynamic_cast<Left*>(static_cast<ecs::Entity*>(it.entity())) != nullptr,
                    "entity-only query returned wrong dynamic type");
            require(++entities < 100, "entity-only query did not terminate");
        }
        require(entities == 2, "entity-only subtype scope incorrect");
    }
    {
        ecs::Table table;
        Left::create(table);
        Right::create(table);
        ecs::RegistryBufferIterator<Right> cursor;
        cursor.setCB(table.getOrCreateManager<Right>().getOrCreateRegistryComponentBuffer<Right>());
        int records = 0;
        while (!cursor.at_end()) {
            require(dynamic_cast<Right*>(cursor.entity()) != nullptr, "restarted registry cursor escaped its subtree");
            require(++records < 100, "registry cursor did not terminate");
            ++cursor;
        }
        require(records == 1, "restarted registry cursor scope incorrect");
    }
    ecs::Table isolated;
    Left::create(isolated);
    Right::create(isolated);
    require(count<Left>(isolated) == 1, "isolated subtype count incorrect");
    require(isolated.getOrCreateManager<Right>().getComponentBuffer<Value>() == nullptr,
            "query prepared a sibling's components");
}
void alignment() {
    for (bool reverse : {false, true}) {
        ecs::Table table;
        auto*      left  = Left::create(table);
        auto*      right = Right::create(table);
        Right::create(table);
        auto initialize = [&](ecs::Entity* entity, int owner) {
            auto* buffer = entity->getComponentManager().getOrCreateComponentBuffer<Value>();
            buffer->emplace(entity->id);
            buffer->at(entity->id).owner = owner;
        };
        if (reverse) {
            initialize(left, 1);
            initialize(right, 2);
        } else {
            initialize(right, 2);
            initialize(left, 1);
        }
        int  rows = 0;
        auto view = ecs::View<Root, const Value>(table);
        for (auto it = view.begin(); it != view.end(); ++it) {
            auto [entity, value] = it.row();
            require(value != nullptr, "query returned absent component");
            const int expected = dynamic_cast<Left*>(entity) ? 1 : (entity->id == 0 ? 2 : 0);
            require(value->owner == expected, "entity/component columns are misaligned");
            require(++rows < 100, "misaligned columns prevented query termination");
        }
        require(rows == 3, "query missed an entity with uneven registry sizes");
        auto* explicitBuffer = left->getComponentManager().getOrCreateComponentBuffer<Explicit>();
        explicitBuffer->emplace(left->id, 17);
        require(count<Root, Explicit>(table) == 1, "non-default component filter incorrect");
        auto* leftBuffer = left->getComponentManager().getComponentBuffer<Value>();
        int   slots      = 0;
        for (auto it = leftBuffer->begin(); it != leftBuffer->end(); ++it) {
            require(++slots < 100, "component iterator escaped its subtree");
        }
        require(slots == 1, "standalone component iterator included a sibling");
    }
}
struct Resource {
    inline static int alive = 0;
    Resource() { ++alive; }
    Resource(Resource&&) { ++alive; }
    ~Resource() { --alive; }
};
class Fallible : public ecs::Entity {
public:
    ENTITY(Fallible, ecs::Entity)
    Resource         resource;
    std::vector<int> data = std::vector<int>(8, 42);
    explicit Fallible(bool fail) {
        if (fail) throw std::runtime_error("injected entity construction failure");
    }
    Fallible(const Fallible&) = delete;
    Fallible(Fallible&&)      = default;
    void release() override { ecs::DestroyEntity(this); }
};
void expectFailure(ecs::Table& table) {
    bool threw = false;
    try {
        Fallible::create(table, true);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    require(threw, "entity constructor did not throw");
}
void reuse() {
    require(Resource::alive == 0, "resource state leaked from another case");
    {
        ecs::Table table;
        expectFailure(table);
        require(count<Fallible>(table) == 0, "failed fresh construction published an entity");
        auto*      entity = Fallible::create(table, false);
        const auto handle = ecs::handle_of(entity);
        const auto id     = entity->id;
        ecs::DestroyEntity(entity);
        for (int attempt = 0; attempt < 2; ++attempt) {
            expectFailure(table);
            require(ecs::try_get(handle) == nullptr, "failed reuse revived a stale handle");
            require(count<Fallible>(table) == 0, "failed reuse became query-visible");
            auto* registry = table.getOrCreateManager<Fallible>().getOrCreateRegistryComponentBuffer<Fallible>();
            auto  begin    = registry->beginEntity();
            auto  end      = registry->endEntity();
            require(*begin == *end, "raw entity iterator exposed an unconstructed slot");
            require(Resource::alive == 0, "failed construction leaked a resource");
        }
        auto* replacement = Fallible::create(table, false);
        require(replacement->id == id, "failed reuse lost its reusable slot");
        require(ecs::try_get(handle) == nullptr, "successful retry revived a stale handle");
        require(replacement->data.front() == 42, "retry lost constructor arguments or resources");
        const auto replacementHandle = ecs::handle_of(replacement);
        ecs::DestroyEntity(replacement);
        {
            ecs::ScopedDefer defer(table);
            expectFailure(table);
            auto*      staged       = Fallible::create(table, false);
            const auto stagedHandle = ecs::handle_of(staged);
            require(ecs::try_get(stagedHandle) == staged, "staged retry handle is invalid");
            require(count<Fallible>(table) == 0, "staged retry became visible before commit");
            require(ecs::try_get(replacementHandle) == nullptr, "staged retry revived old generation");
        }
        require(count<Fallible>(table) == 1, "staged retry was not published");
    }
    require(Resource::alive == 0, "Table destruction leaked or destroyed resources twice");
    {
        ecs::Table table;
        ecs::DestroyEntity(Fallible::create(table, false));
        expectFailure(table);
        // Destruction directly after failed reuse must also be safe.
    }
    require(Resource::alive == 0, "failed-slot Table destruction corrupted resource lifetime");
}
class FailingAdmission final : public ecs::IComponentSlotBuffer {
public:
    bool fail = true;
    std::vector<std::unique_ptr<int>> owned;
    uint32_t size() const override { return static_cast<uint32_t>(owned.size()); }
    const std::type_info& getType() const override { return typeid(FailingAdmission); }
    void ensure_space(uint32_t count) override {
        owned.resize(count);
        owned[count-1] = std::make_unique<int>(42);
        if (fail) throw std::bad_alloc();
    }
    void transfer_slot(uint32_t,uint32_t,ecs::IComponentSlotBuffer*) override {}
    ecs::IComponentSlotBuffer* ensure_equivalent(ecs::IComponentManager*) override { return nullptr; }
    void reset_slot(uint32_t id) override {
        if (id < owned.size()) owned[id].reset();
    }
};
void creationFailure() {
    for (const bool deferred : {false,true}) {
        ecs::Table table;
        auto* existing=Root::create(table);
        const auto existingHandle=ecs::handle_of(existing);
        require(count<Root>(table)==1,"initial entity missing");
        auto& manager=table.getOrCreateManager<Root>();
        auto* failing=new FailingAdmission;
        manager.components.emplace(std::type_index(typeid(FailingAdmission)),failing);
        if (deferred) table.begin_defer();
        bool rejected=false;
        try { Root::create(table); } catch (const std::bad_alloc&) { rejected=true; }
        require(rejected,"component admission did not reject creation");
        require(count<Root>(table)==1,"failed creation left a visible record");
        require(failing->owned.size()==2 && !failing->owned[1],"failed creation retained provisional component resources");
        if (deferred) table.end_defer();
        table.commit();
        require(count<Root>(table)==1,"commit published a failed record");
        require(ecs::try_get(existingHandle)==existing,"rollback invalidated an unrelated entity");
        failing->fail=false;
        auto* retry=Root::create(table);
        require(retry->id==1 && retry->generation>1,"failed slot was not recycled with a retired generation");
        require(count<Root>(table)==2,"retry did not publish exactly one entity");
        ecs::DestroyEntity(retry);
        require(!failing->owned[1],"ordinary destruction retained admitted component resources");
    }
}
struct ComponentResource {
    inline static int alive = 0;
    inline static int destroyed = 0;
    std::unique_ptr<int> payload;
    explicit ComponentResource(int value) : payload(std::make_unique<int>(value)) {
        if (value < 0) throw std::runtime_error("injected component constructor failure");
        ++alive;
    }
    ComponentResource(ComponentResource&& other) noexcept : payload(std::move(other.payload)) { ++alive; }
    ~ComponentResource() { --alive; ++destroyed; }
};
static_assert(!std::is_copy_constructible_v<ecs::ComponentBuffer<ComponentResource>>);
static_assert(!std::is_move_constructible_v<ecs::ComponentBuffer<ComponentResource>>);
void componentTeardown() {
    require(ComponentResource::alive == 0, "resource leaked from another case");
    ComponentResource::destroyed = 0;
    {
        ecs::Table table;
        auto* first = Root::create(table);
        auto* gap = Root::create(table);
        auto* last = Root::create(table);
        ecs::ComponentRef<ComponentResource>(first).emplace(1);
        bool threw = false;
        try { ecs::ComponentRef<ComponentResource>(gap).emplace(-1); }
        catch (const std::runtime_error&) { threw = true; }
        require(threw, "component constructor did not throw");
        ecs::ComponentRef<ComponentResource>(last).emplace(3);
        ecs::DestroyEntity(first);
        require(ComponentResource::alive == 1 && ComponentResource::destroyed == 1,
                "explicit destruction did not destroy exactly its live component");
    }
    require(ComponentResource::alive == 0 && ComponentResource::destroyed == 2,
            "Table teardown must destroy remaining attached values exactly once, skipping failed/dead slots");
    {
        ecs::Table source, target;
        auto* from = Root::create(source);
        auto* to = Root::create(target);
        auto* sourceBuffer = from->getComponentManager().getOrCreateComponentBuffer<ComponentResource>();
        auto* targetBuffer = to->getComponentManager().getOrCreateComponentBuffer<ComponentResource>();
        sourceBuffer->emplace(from->id, 7);
        targetBuffer->transfer_slot(from->id, to->id, sourceBuffer);
        require(!sourceBuffer->has(from->id) && targetBuffer->has(to->id), "transfer did not move presence");
    }
    require(ComponentResource::alive == 0, "transferred attached component survived both Table owners");
}
struct TeardownWitness {
    ecs::TableLifetime owner;
    bool* retired;
    TeardownWitness(ecs::TableLifetime value, bool* result) : owner(value), retired(result) {}
    ~TeardownWitness() { *retired = !owner.isAlive(); }
};
void tableLifetime() {
    ecs::TableLifetime empty, first, copy;
    require(!empty.isAlive() && !empty.sameOwner(empty), "empty witness has an owner");
    alignas(ecs::Table) unsigned char storage[sizeof(ecs::Table)];
    bool retiredDuringComponents = false;
    auto* table = new (storage) ecs::Table();
    first = table->lifetime();
    copy = first;
    require(first.isAlive() && first.sameOwner(copy), "live owner identity was lost");
    {
        ecs::Table other;
        require(!first.sameOwner(other.lifetime()), "distinct worlds share identity");
        auto* actor = Root::create(*table);
        ecs::ComponentRef<TeardownWitness>(actor).emplace(first, &retiredDuringComponents);
    }
    table->~Table();
    require(retiredDuringComponents, "world remained live during component teardown");
    require(!first.isAlive() && first.sameOwner(copy), "expired identity was lost");
    table = new (storage) ecs::Table();
    auto replacement = table->lifetime();
    require(replacement.isAlive() && !replacement.sameOwner(first), "address reuse revived old identity");
    table->~Table();
    require(!replacement.isAlive(), "witness retained its world");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        const std::string selected = argc > 1 ? argv[1] : "all";
        if (selected == "table_lifetime" || selected == "all") tableLifetime();
        if (selected == "scope" || selected == "all") scope();
        if (selected == "alignment" || selected == "all") alignment();
        if (selected == "reuse" || selected == "all") reuse();
        if (selected == "creation_failure" || selected == "all") creationFailure();
        if (selected == "component_teardown" || selected == "all") componentTeardown();
        require(selected == "table_lifetime" || selected == "scope" || selected == "alignment" || selected == "reuse" || selected == "creation_failure" || selected == "component_teardown" || selected == "all",
                "unknown regression case");
        std::cout << selected << ": passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
