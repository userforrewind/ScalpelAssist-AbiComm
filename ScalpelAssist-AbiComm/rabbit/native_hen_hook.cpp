#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <windows.h>

struct NativeHenState {
    std::uintptr_t image_base;
    volatile std::int32_t flag;
    volatile std::int32_t stage;
    void* game_state;
    void* entity;
    float position[3];
    std::uint32_t reserved;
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

static_assert(sizeof(NativeHenState) == 112);
static_assert(offsetof(NativeHenState, flag) == 8);
static_assert(offsetof(NativeHenState, calls) == 88);

extern "C" void native_hen_run(NativeHenState* state, void* game_state);

extern "C" __declspec(dllexport) LRESULT CALLBACK NativeHenHook(int code, WPARAM wparam, LPARAM lparam) {
    if (code != HC_ACTION) {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }

    wchar_t name[64]{};
    swprintf_s(name, L"Local\\ScalpelNativeHen_%lu", GetCurrentProcessId());
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!mapping) {
        return CallNextHookEx(nullptr, code, wparam, lparam);
    }

    auto* state = static_cast<NativeHenState*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(NativeHenState)));
    if (state) {
        if (state->magic[0] == 'N' && state->magic[1] == 'H' && state->magic[2] == 'E' && state->magic[3] == 'N') {
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(&state->hook_hits));
            auto* game_state = *reinterpret_cast<void**>(state->image_base + 0x208c080);
            state->last_game_state = game_state;
            if (game_state && *reinterpret_cast<void**>(static_cast<char*>(game_state) + 0x298)) {
                if (!state->cancelled && InterlockedCompareExchange(
                        reinterpret_cast<volatile LONG*>(&state->flag), 1, 0) == 0) {
                    InterlockedIncrement(reinterpret_cast<volatile LONG*>(&state->calls));
                    native_hen_run(state, game_state);
                }
            } else {
                InterlockedIncrement(reinterpret_cast<volatile LONG*>(&state->context_rejections));
            }
        }
        UnmapViewOfFile(state);
    }
    CloseHandle(mapping);
    return CallNextHookEx(nullptr, code, wparam, lparam);
}
