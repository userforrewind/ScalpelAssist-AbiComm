#pragma once
#include <cstdint>
#include <string_view>

// Per-binary engine layout. The SQF payload stores the pinned client RVAs as
// immediate displacements; the injector rewrites those immediates to the
// target profile before the payload is written into the remote process.
//
// `verified` is honest provenance, not a switch: the client RVAs come from the
// pinned IDB (build_profile.hpp). The server RVAs are derived by cross-build
// matching of the same instruction/rodata and are additionally checked at
// runtime by PayloadInjector before anything is executed.
namespace scalpel::profile {

struct EngineLayout {
    std::string_view process_name;
    std::string_view image_sha256;
    std::uint64_t allocator_global;   // [image_base + x] -> allocator interface
    std::uint64_t game_state_global;  // [image_base + x] -> game-state object
    std::uint64_t world_global;       // [image_base + x] -> world pointer
    std::uint64_t compile_handler;    // registered under "compile"
    std::uint64_t code_ctor;          // GameValue code constructor
    std::uint64_t spawn_handler;      // registered under "spawn"
    std::uint64_t gamevalue_vtable;   // GameValue wrapper vtable (rdata)
    bool offsets_verified;
};

// arma3_x64.exe, SHA-256 3046ad...b8bc. Confirmed through IDA and live reads.
inline constexpr EngineLayout client{
    "arma3_x64.exe",
    "3046ad023cffafdf48e1acff4898ca0463295287efa3635665860c4a9683b8bc",
    0x20880C8,
    0x208C080,
    0x22116A8,
    0x2E4F90,
    0x2EE2C0,
    0x52E800,
    0x1A901D8,
    true};

// arma3server_x64.exe, same Steam build. RVAs derived by matching the shared
// engine code/rodata between the two images (work/derive_globals.py,
// work/verify_profile.py). The game-value vtable and allocator interface were
// confirmed structurally; the remaining slots are guarded at runtime.
inline constexpr EngineLayout server{
    "arma3server_x64.exe",
    "caf71796d975e1e4411bf083d0f236e77c6e5726834b7321dbc0592478f5d82d",
    0x1C320F8,
    0x1C35C60,   // pending re-derivation (see docs/injector.md)
    0x1D01CA0,
    0x4AB050,
    0x272BD0,
    0x4ABBB0,
    0x1722278,
    false};

}  // namespace scalpel::profile
