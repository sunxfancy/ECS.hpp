#include <ECS.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
namespace {
thread_local bool failNext = false;
struct Counter {
    static int alive;
    Counter() { ++alive; }
    explicit Counter(int) { ++alive; }
    Counter(Counter&&) noexcept { ++alive; }
    ~Counter() { --alive; }
};
int Counter::alive = 0;
class Root : public ecs::Entity {
public:
    ENTITY(Root, ecs::Entity)
    void release() override { ecs::DestroyEntity(this); }
};
}
void* operator new(std::size_t size) {
    if (failNext) { failNext = false; throw std::bad_alloc(); }
    if (void* result = std::malloc(size ? size : 1)) return result;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* value) noexcept { std::free(value); }
void operator delete[](void* value) noexcept { std::free(value); }
void operator delete(void* value,std::size_t) noexcept { std::free(value); }
void operator delete[](void* value,std::size_t) noexcept { std::free(value); }
int main(int argc,char** argv) {
    if (argc != 2) return 1;
    if (std::strcmp(argv[1], "table_lifetime") == 0) {
        ecs::TableLifetime witness;
        bool threw = false;
        failNext = true;
        try { ecs::Table rejected; } catch (const std::bad_alloc&) { threw = true; }
        failNext = false;
        if (!threw) return 9;
        {
            ecs::Table retry;
            failNext = true;
            witness = retry.lifetime();
            auto copy = witness;
            const bool valid = copy.isAlive() && witness.sameOwner(copy);
            const bool noAllocation = failNext;
            failNext = false;
            if (!valid || !noAllocation) return 10;
        }
        if (witness.isAlive()) return 11;
        return 0;
    }
    const bool transfer = std::strcmp(argv[1],"transfer") == 0;
    const bool emplace = std::strcmp(argv[1],"emplace") == 0;
    if (!transfer && !emplace && std::strcmp(argv[1],"get") != 0) return 2;
    {
        ecs::Table sourceTable, targetTable;
        Root* source = nullptr;
        Root* target = nullptr;
        { ecs::ScopedTable scope(sourceTable); source = Root::create(); }
        { ecs::ScopedTable scope(targetTable); target = Root::create(); }
        auto* from = source->getComponentManager().getOrCreateComponentBuffer<Counter>();
        auto* to = target->getComponentManager().getOrCreateComponentBuffer<Counter>();
        to->ensure_space(target->id + 1);
        if (transfer) from->emplace(source->id,7);
        if (Counter::alive != (transfer ? 1 : 0)) return 3;
        bool threw = false;
        failNext = true;
        try {
            if (transfer) to->transfer_slot(source->id,target->id,from);
            else if (emplace) to->emplace(target->id,7);
            else (void)to->get(target->id);
        } catch (const std::bad_alloc&) { threw = true; }
        failNext = false;
        if (!threw || to->has(target->id) || Counter::alive != (transfer ? 1 : 0)) return 4;
        if (transfer) {
            if (!from->has(source->id)) return 5;
            to->transfer_slot(source->id,target->id,from);
            if (from->has(source->id)) return 6;
        } else if (emplace) to->emplace(target->id,7);
        else (void)to->get(target->id);
        if (!to->has(target->id) || Counter::alive != 1) return 7;
        ecs::DestroyEntity(source);
        ecs::DestroyEntity(target);
    }
    if (Counter::alive != 0) return 8;
    std::puts("Presence storage admitted before component construction; rollback and retry preserve lifetimes");
    return 0;
}
