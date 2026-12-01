#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {
constexpr std::uintptr_t frame_update_rva = 0x11527e0;
constexpr std::uintptr_t frame_counter_rva = 0x2251360;
constexpr std::uintptr_t world_pointer_rva = 0x22116a8;
constexpr std::uintptr_t add_force_rva = 0xb444d0;
constexpr std::uintptr_t add_torque_rva = 0xb444f0;
constexpr std::uintptr_t entity_type_rva = 0x20bc3dc;
constexpr std::array<std::uintptr_t, 10> collections{
    0x1c48, 0x1d18, 0x1de0, 0x1ea8, 0x1f70,
    0x2368, 0x2430, 0x24f8, 0x25c0, 0x2688};
constexpr float radius_squared = 5000.0f * 5000.0f;
constexpr std::size_t stolen_bytes = 15;
using FrameUpdate = void (*)(void*, float, void*, void*);
using AddForce = void (*)(void*, const float*, const float*, bool);
using AddTorque = void (*)(void*, const float*, bool);
using TypeCheck = bool (*)(void*, const void*);
using BooleanMethod = bool (*)(void*);

std::uintptr_t image_base = 0;
FrameUpdate original_frame = nullptr;
volatile LONG enabled = 0;
volatile LONG last_frame = -1;
volatile LONG frame_count = 0;
volatile LONG affected_last = 0;
volatile LONG impulse_count = 0;
volatile LONG movement_mm = 0;
volatile LONG load_percent = 100;
std::uintptr_t sampled_entity = 0;
float sampled_position[3]{};

bool plausible(std::uintptr_t address) {
    return address >= 0x10000 && address <= 0x7ffffffeffff;
}

template <typename T> T read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

bool apply_to_entity(std::uintptr_t entity, const float* origin, float sign, float* sample) {
    if (!plausible(entity)) return false;
    const auto state = read<std::uintptr_t>(entity + 0xd0);
    if (!plausible(state)) return false;
    const auto* position = reinterpret_cast<const float*>(state + 0x2c);
    const float dx = position[0] - origin[0];
    const float dy = position[1] - origin[1];
    const float dz = position[2] - origin[2];
    const float distance_squared = dx * dx + dy * dy + dz * dz;
    if (!std::isfinite(distance_squared) || distance_squared > radius_squared) return false;

    const auto table = read<std::uintptr_t>(entity);
    if (!plausible(table)) return false;
    const auto type_check = read<TypeCheck>(table + 0xc8);
    const auto physical = read<BooleanMethod>(table + 0x1d0);
    const auto local_holder = read<BooleanMethod>(table + 0x50);
    if (!type_check || !physical || !local_holder ||
        !type_check(reinterpret_cast<void*>(entity), reinterpret_cast<void*>(image_base + entity_type_rva)) ||
        !physical(reinterpret_cast<void*>(entity)) ||
        !local_holder(reinterpret_cast<void*>(entity))) return false;

    if (sample) std::memcpy(sample, position, sizeof(sampled_position));

    // Both calls dispatch to the entity's PhysX holder. Zero is its local centre.
    const float force[3]{0.015f * sign, 0.0f, 0.0f};
    const float torque[3]{0.0f, 0.015f * sign, 0.0f};
    const float centre[3]{};
    reinterpret_cast<AddForce>(image_base + add_force_rva)(
        reinterpret_cast<void*>(entity + 0x30), force, centre, true);
    reinterpret_cast<AddTorque>(image_base + add_torque_rva)(
        reinterpret_cast<void*>(entity + 0x30), torque, true);
    return true;
}

void pulse() {
    const LONG frame = read<LONG>(image_base + frame_counter_rva);
    LONG previous = last_frame;
    if (frame == previous || InterlockedCompareExchange(&last_frame, frame, previous) != previous) return;
    if (static_cast<unsigned long>(frame) % 100 >= static_cast<unsigned long>(load_percent)) return;
    const auto world = read<std::uintptr_t>(image_base + world_pointer_rva);
    if (!plausible(world)) return;
    const auto actor_reference = read<std::uintptr_t>(world + 0x2d80);
    if (!plausible(actor_reference)) return;
    const auto actor = read<std::uintptr_t>(actor_reference + 8);
    if (!plausible(actor)) return;
    const auto actor_state = read<std::uintptr_t>(actor + 0xd0);
    if (!plausible(actor_state)) return;
    const auto* origin = reinterpret_cast<const float*>(actor_state + 0x2c);
    const float sign = (frame & 1) ? 1.0f : -1.0f;
    LONG affected = 0;
    std::uintptr_t first_entity = 0;
    float first_position[3]{};
    for (const auto offset : collections) {
        const auto array = read<std::uintptr_t>(world + offset + 8);
        const auto count = read<LONG>(world + offset + 0x10);
        if (!plausible(array) || count <= 0 || count > 8192) continue;
        for (LONG index = 0; index < count; ++index) {
            const auto entity = read<std::uintptr_t>(array + static_cast<std::uintptr_t>(index) * 8);
            if (entity != actor && apply_to_entity(entity, origin, sign,
                                                  affected == 0 ? first_position : nullptr)) {
                if (affected == 0) first_entity = entity;
                ++affected;
            }
        }
    }
    LONG movement = 0;
    if (first_entity && first_entity == sampled_entity) {
        const float dx = first_position[0] - sampled_position[0];
        const float dy = first_position[1] - sampled_position[1];
        const float dz = first_position[2] - sampled_position[2];
        movement = static_cast<LONG>(std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0f);
    }
    sampled_entity = first_entity;
    std::memcpy(sampled_position, first_position, sizeof(sampled_position));
    InterlockedExchange(&movement_mm, movement);
    InterlockedExchange(&affected_last, affected);
    InterlockedExchangeAdd(&impulse_count, affected * 2);
    InterlockedIncrement(&frame_count);
}

DWORD WINAPI status_writer(void*) {
    wchar_t local_data[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local_data, MAX_PATH)) return 1;
    const std::wstring directory = std::wstring(local_data) + L"\\ScalpelAssist";
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring path = directory + L"\\micro-" + std::to_wstring(GetCurrentProcessId()) + L".status";
    const std::wstring temporary = path + L".tmp";
    const std::wstring load_path = directory + L"\\micro-" + std::to_wstring(GetCurrentProcessId()) + L".load";
    for (;;) {
        HANDLE settings = CreateFileW(load_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (settings != INVALID_HANDLE_VALUE) {
            char value[8]{};
            DWORD length{};
            if (ReadFile(settings, value, sizeof(value) - 1, &length, nullptr) && length > 0) {
                char* end{};
                const long requested = strtol(value, &end, 10);
                if (end != value && requested >= 1 && requested <= 100) InterlockedExchange(&load_percent, requested);
            }
            CloseHandle(settings);
        }
        char report[256]{};
        const int length = sprintf_s(report, sizeof(report),
            "pid=%lu\nenabled=%ld\nframes=%ld\naffected=%ld\nimpulses=%ld\nmovement_mm=%ld\nload_percent=%ld\n",
            GetCurrentProcessId(), enabled, frame_count, affected_last, impulse_count, movement_mm, load_percent);
        if (length > 0) {
            HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE) {
                DWORD written{};
                const bool saved = WriteFile(file, report, static_cast<DWORD>(length), &written, nullptr) &&
                    written == static_cast<DWORD>(length);
                CloseHandle(file);
                if (saved) MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
        Sleep(1000);
    }
}

void frame_hook(void* world, float timestep, void* first, void* second) {
    original_frame(world, timestep, first, second);
    if (enabled) pulse();
}

void write_jump(unsigned char* destination, const void* target) {
    destination[0] = 0xff;
    destination[1] = 0x25;
    std::memset(destination + 2, 0, 4);
    std::memcpy(destination + 6, &target, sizeof(target));
}

struct SuspendedThreads {
    std::vector<HANDLE> handles;
    ~SuspendedThreads() {
        for (HANDLE handle : handles) {
            ResumeThread(handle);
            CloseHandle(handle);
        }
    }
    bool suspend_away_from(std::uintptr_t start) {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        bool safe = Thread32First(snapshot, &entry) != FALSE;
        if (!safe) {
            CloseHandle(snapshot);
            return false;
        }
        while (safe) {
            if (entry.th32OwnerProcessID == GetCurrentProcessId() &&
                entry.th32ThreadID != GetCurrentThreadId()) {
                HANDLE handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
                if (!handle || SuspendThread(handle) == DWORD(-1)) {
                    if (handle) CloseHandle(handle);
                    CloseHandle(snapshot);
                    return false;
                }
                handles.push_back(handle);
                CONTEXT context{};
                context.ContextFlags = CONTEXT_CONTROL;
                if (!GetThreadContext(handle, &context) ||
                    (context.Rip >= start && context.Rip < start + stolen_bytes)) {
                    CloseHandle(snapshot);
                    return false;
                }
            }
            safe = Thread32Next(snapshot, &entry) != FALSE;
        }
        CloseHandle(snapshot);
        return true;
    }
};

bool install_hook() {
    auto* entry = reinterpret_cast<unsigned char*>(image_base + frame_update_rva);
    // The pinned prologue is three five-byte register saves.
    constexpr unsigned char expected[stolen_bytes]{
        0x4c, 0x89, 0x4c, 0x24, 0x20,
        0x4c, 0x89, 0x44, 0x24, 0x18,
        0x48, 0x89, 0x4c, 0x24, 0x08};
    if (std::memcmp(entry, expected, stolen_bytes) != 0) return false;
    auto* trampoline = static_cast<unsigned char*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!trampoline) return false;
    std::memcpy(trampoline, expected, stolen_bytes);
    write_jump(trampoline + stolen_bytes, entry + stolen_bytes);
    FlushInstructionCache(GetCurrentProcess(), trampoline, 64);
    original_frame = reinterpret_cast<FrameUpdate>(trampoline);

    for (int attempt = 0; attempt < 100; ++attempt) {
        {
            SuspendedThreads threads;
            if (threads.suspend_away_from(reinterpret_cast<std::uintptr_t>(entry))) {
                DWORD protection{};
                if (!VirtualProtect(entry, stolen_bytes, PAGE_EXECUTE_READWRITE, &protection)) return false;
                unsigned char patch[stolen_bytes]{};
                write_jump(patch, reinterpret_cast<const void*>(&frame_hook));
                patch[14] = 0x90;
                std::memcpy(entry, patch, stolen_bytes);
                FlushInstructionCache(GetCurrentProcess(), entry, stolen_bytes);
                DWORD restored{};
                VirtualProtect(entry, stolen_bytes, protection, &restored);
                return true;
            }
        }
        Sleep(1);
    }
    VirtualFree(trampoline, 0, MEM_RELEASE);
    original_frame = nullptr;
    return false;
}
}

extern "C" __declspec(dllexport) DWORD WINAPI StartMicroOscillation(void*) {
    static volatile LONG installed = 0;
    const LONG state = InterlockedCompareExchange(&installed, 1, 0);
    if (state == 2) {
        InterlockedExchange(&enabled, 1);
        return 0;
    }
    if (state != 0) return 1;
    image_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"arma3_x64.exe"));
    if (!image_base || !install_hook()) {
        InterlockedExchange(&installed, 0);
        return 2;
    }
    HMODULE pinned{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(&StartMicroOscillation), &pinned);
    HANDLE writer = CreateThread(nullptr, 0, status_writer, nullptr, 0, nullptr);
    if (writer) CloseHandle(writer);
    InterlockedExchange(&installed, 2);
    InterlockedExchange(&enabled, 1);
    return 0;
}

extern "C" __declspec(dllexport) DWORD WINAPI StopMicroOscillation(void*) {
    InterlockedExchange(&enabled, 0);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }
