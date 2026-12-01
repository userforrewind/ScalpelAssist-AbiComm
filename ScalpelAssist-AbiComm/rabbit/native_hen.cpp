#include <cstddef>
#include <cstdint>
#include <intrin.h>

// Layout and function RVAs were checked in the pinned arma3_x64.exe IDB.
struct GameValue {
    std::uintptr_t vtable;
    void* data;
};

struct EngineArray {
    GameValue* values;
    std::int32_t count;
    std::int32_t padding;
    std::int32_t capacity;
    std::int32_t padding2;
};

struct NativeHenState {
    std::uintptr_t image_base;
    volatile std::int32_t flag;
    volatile std::int32_t stage;
    void* game_state;
    void* entity;
    float position[3];
    std::uint32_t batch_count;
    char magic[8];
    std::uintptr_t original_target;
    char class_name[16];
    char placement_mode[8];
    volatile std::int32_t calls;
    volatile std::int32_t cancelled;
    volatile std::int32_t hook_hits;
    volatile std::int32_t context_rejections;
    void* last_game_state;
};

static_assert(sizeof(GameValue) == 16);
static_assert(sizeof(EngineArray) == 24);
static_assert(sizeof(NativeHenState) == 112);
static_assert(offsetof(NativeHenState, flag) == 8);
static_assert(offsetof(NativeHenState, original_target) == 56);
static_assert(offsetof(NativeHenState, calls) == 88);
static_assert(offsetof(NativeHenState, hook_hits) == 96);
static_assert(offsetof(NativeHenState, last_game_state) == 104);

struct DriverHookState {
    std::uintptr_t set_hook;
    std::uintptr_t post_message;
    std::uintptr_t unhook;
    std::uintptr_t call_next;
    std::uintptr_t hook_proc;
    std::uint32_t thread_id;
    volatile std::int32_t status;
    void* hook_handle;
    void* window;
    std::uintptr_t sleep;
    std::uintptr_t add_function_table;
};

static_assert(sizeof(DriverHookState) == 80);
extern "C" NativeHenState hen_state;
extern "C" DriverHookState driver_hook_state;
extern "C" volatile std::uint32_t micro_mode;
extern "C" volatile std::uint32_t micro_result;
extern "C" std::uintptr_t micro_mapped_base;
extern "C" std::uintptr_t micro_mapped_entry;
extern "C" std::uintptr_t micro_mapped_export;
extern "C" std::uintptr_t micro_exception_table;
extern "C" std::uint32_t micro_exception_count;
extern "C" void native_hen_run(NativeHenState* state, void* game_state);

extern "C" std::intptr_t native_hen_driver_hook(int code, std::uintptr_t wparam, std::intptr_t lparam) {
    auto& state = hen_state;
    auto& hook = driver_hook_state;
    void* handle = hook.hook_handle;
    if (code == 0 && state.magic[0] == 'N' && !state.cancelled) {
        ++state.hook_hits;
        if (micro_mode) {
            if (_InterlockedCompareExchange(reinterpret_cast<volatile long*>(&state.flag), 1, 0) == 0) {
                bool ready = true;
                if (micro_mode == 2) {
                    ready = reinterpret_cast<int (*)(void*, unsigned long, std::uintptr_t)>(
                        hook.add_function_table)(reinterpret_cast<void*>(micro_exception_table),
                                           micro_exception_count, micro_mapped_base) != 0;
                    if (ready)
                        ready = reinterpret_cast<int (*)(void*, unsigned long, void*)>(
                            micro_mapped_entry)(reinterpret_cast<void*>(micro_mapped_base), 1, nullptr) != 0;
                }
                micro_result = ready ? reinterpret_cast<unsigned long (*)(void*)>(
                    micro_mapped_export)(nullptr) : 0xffffffffu;
                state.entity = reinterpret_cast<void*>(micro_mapped_base);
                state.flag = ready && micro_result == 0 ? 2 : 3;
                hook.status = 4;
                reinterpret_cast<int (*)(void*)>(hook.unhook)(handle);
                hook.hook_handle = nullptr;
            }
            return reinterpret_cast<std::intptr_t (*)(void*, int, std::uintptr_t, std::intptr_t)>(hook.call_next)(
                handle, code, wparam, lparam);
        }
        auto* game_state = *reinterpret_cast<void**>(state.image_base + 0x208c080);
        state.last_game_state = game_state;
        if (game_state && *reinterpret_cast<void**>(static_cast<char*>(game_state) + 0x298)) {
            if (_InterlockedCompareExchange(reinterpret_cast<volatile long*>(&state.flag), 1, 0) == 0) {
                native_hen_run(&state, game_state);
                hook.status = 4;
                reinterpret_cast<int (*)(void*)>(hook.unhook)(handle);
                hook.hook_handle = nullptr;
            }
        } else {
            ++state.context_rejections;
        }
    }
    return reinterpret_cast<std::intptr_t (*)(void*, int, std::uintptr_t, std::intptr_t)>(hook.call_next)(
        handle, code, wparam, lparam);
}

extern "C" unsigned long native_hen_driver_entry(void*) {
    auto& hook = driver_hook_state;
    hook.hook_handle = reinterpret_cast<void* (*)(int, void*, void*, unsigned long)>(hook.set_hook)(
        3, reinterpret_cast<void*>(hook.hook_proc), nullptr, hook.thread_id);
    if (!hook.hook_handle) {
        hook.status = 2;
        return 2;
    }
    hook.status = 1;
    if (!reinterpret_cast<int (*)(void*, unsigned int, std::uintptr_t, std::intptr_t)>(hook.post_message)(
            hook.window, 0, 0, 0)) {
        reinterpret_cast<int (*)(void*)>(hook.unhook)(hook.hook_handle);
        hook.hook_handle = nullptr;
        hook.status = 3;
        return 3;
    }
    for (int tick = 0; tick < 300 && hook.status == 1; ++tick) {
        reinterpret_cast<void (*)(unsigned long)>(hook.sleep)(100);
    }
    if (hook.hook_handle) {
        reinterpret_cast<int (*)(void*)>(hook.unhook)(hook.hook_handle);
        hook.hook_handle = nullptr;
        hook.status = 5;
    }
    return 0;
}

extern "C" unsigned long native_hen_driver_cleanup(void*) {
    auto& hook = driver_hook_state;
    hen_state.cancelled = 1;
    if (hook.hook_handle) {
        reinterpret_cast<int (*)(void*)>(hook.unhook)(hook.hook_handle);
        hook.hook_handle = nullptr;
    }
    hook.status = 5;
    return 0;
}

struct Engine {
    std::uintptr_t image_base;

    template <typename Function>
    Function function(std::uintptr_t rva) const {
        return reinterpret_cast<Function>(image_base + rva);
    }

    void* allocate(std::size_t bytes) const {
        void* allocator = *reinterpret_cast<void**>(image_base + 0x20880c8);
        auto table = *reinterpret_cast<std::uintptr_t**>(allocator);
        return reinterpret_cast<void* (*)(void*, std::size_t)>(table[1])(allocator, bytes);
    }

    void free(void* memory) const {
        void* allocator = *reinterpret_cast<void**>(image_base + 0x20880c8);
        auto table = *reinterpret_cast<std::uintptr_t**>(allocator);
        reinterpret_cast<void (*)(void*, void*)>(table[3])(allocator, memory);
    }

    void initialize(GameValue& value) const {
        value.vtable = image_base + 0x1a901d8;
        value.data = nullptr;
    }

    void destroy(GameValue& value) const {
        function<void (*)(GameValue*, unsigned char)>(0x147db0)(&value, 0);
    }

    bool array(GameValue& output, std::int32_t count) const {
        EngineArray storage;
        storage.values = count ? static_cast<GameValue*>(allocate(sizeof(GameValue) * count)) : nullptr;
        storage.count = count;
        storage.padding = 0;
        storage.capacity = count;
        storage.padding2 = 0;
        if (count && !storage.values) return false;
        for (std::int32_t index = 0; index < count; ++index) initialize(storage.values[index]);
        // This constructor takes ownership of storage, including its failure path.
        function<GameValue* (*)(GameValue*, EngineArray*)>(0x2c0660)(&output, &storage);
        return output.data != nullptr;
    }

    bool string(GameValue& output, char* text) const {
        void* header = function<void* (*)(char*)>(0x127440)(text);
        if (!header) return false;
        // The newly allocated header has reference count zero. GameDataString owns it.
        function<GameValue* (*)(GameValue*, void**)>(0x2c0470)(&output, &header);
        if (!output.data) free(header);
        return output.data != nullptr;
    }

    bool scalar(GameValue& output, float number) const {
        function<GameValue* (*)(GameValue*, float)>(0x2c0500)(&output, number);
        return output.data != nullptr;
    }

    GameValue* elements(GameValue& array_value) const {
        return *reinterpret_cast<GameValue**>(static_cast<char*>(array_value.data) + 24);
    }
};

extern "C" void native_hen_run(NativeHenState* state, void* game_state) {
    state->game_state = game_state;
    if (!game_state || state->cancelled) {
        state->flag = 5;
        return;
    }

    Engine engine{state->image_base};
    const std::uint32_t target = state->batch_count ? state->batch_count : 1;
    for (std::uint32_t index = 0; index < target && !state->cancelled; ++index) {
    state->stage = 1;
    GameValue arguments;
    GameValue result;
    engine.initialize(arguments);
    engine.initialize(result);
    bool ready = engine.array(arguments, 5);
    if (ready) {
        GameValue* items = engine.elements(arguments);
        state->stage = 2;
        ready = engine.string(items[0], state->class_name) && engine.array(items[1], 3);
        if (ready) {
            GameValue* coordinates = engine.elements(items[1]);
            ready = engine.scalar(coordinates[0], state->position[0])
                && engine.scalar(coordinates[1], state->position[1])
                && engine.scalar(coordinates[2], state->position[2])
                && engine.array(items[2], 0)
                && engine.scalar(items[3], 0.0f)
                && engine.string(items[4], state->placement_mode);
        }
    }

    std::int32_t outcome = 4;
    if (ready && !state->cancelled) {
        state->stage = 3;
        engine.function<GameValue* (*)(GameValue*, void*, GameValue*)>(0x4619f0)(
            &result, game_state, &arguments);
        state->stage = 4;
        state->entity = engine.function<void* (*)(GameValue*)>(0x8df6f0)(&result);
        outcome = state->entity ? 2 : 3;
        if (state->entity) ++state->calls;
    } else if (state->cancelled) {
        outcome = 5;
    }

    state->stage = 5;
    engine.destroy(result);
    engine.destroy(arguments);
    state->stage = 6;
    if (outcome != 2) {
        state->flag = outcome;
        return;
    }
    }
    state->flag = state->calls == static_cast<std::int32_t>(target) ? 2 : 5;
}
