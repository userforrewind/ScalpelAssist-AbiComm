# Custom injector (client and dedicated server)

`src/payload_injector.hpp` is the injector. `src/sqf_payload.asm` (compiled to
`src/sqf_payload_bytes.hpp`) is only the payload it injects. The injector owns
the target profile, rewrites the payload for that binary, validates the live
engine objects and then runs the payload.

## No standard primitives

The injector opens **no process handle**. It never calls `OpenProcess`,
`WriteProcessMemory`, `VirtualAllocEx`, `CreateRemoteThread` or `QueueUserAPC`.
Everything goes through the already-running shared-memory driver:

| Command | Operation |
| --- | --- |
| `3` | target image base (read from the target PEB in kernel mode) |
| `7` | `ALLOC` inside the target address space |
| `2` | `WRITE` |
| `12` | `FLUSH` instruction cache over the written range |
| `10` | `EXEC` — the driver creates the remote thread from kernel mode |
| `11` | `FREE` |

The channel is the `NaCoreFilter` mapping: `HKLM\SYSTEM\NaCoreFilter` holds the
session `Key` and the `Shm` suffix, the mapping is `Global\<Shm>`, the client
mutex is `Global\RobRunSharedMemClient` and the optional request event is
`Global\<Shm>_Req`. `src/shared_memory_driver.hpp` is the client side.

## Why the payload is two-stage

Driver command `10` resolves `RtlCreateUserThread`, starts the payload on a new
thread and then calls `ZwWaitForSingleObject(thread, 0, -10s)`. On timeout it
returns `0xC00000B5` (`STATUS_IO_TIMEOUT`). Arma's script handlers are main
thread affine: calling them from a foreign thread blocks, so the single-stage
payload always ended in that timeout.

The payload is therefore split:

1. **`SqfEntry`** — runs on the driver thread. It installs a thread-local
   `WH_GETMESSAGE` hook (`SetWindowsHookExW`) on the game's message-pumping
   thread, posts one `WM_NULL` to that thread and returns. No engine call is
   made, so the driver wait completes immediately.
2. **`SqfHook`** — runs on the game thread the next time it pumps a message.
   It performs the engine work there, where the thread-local state the engine
   expects is valid, then calls `UnhookWindowsHookEx` and `CallNextHookEx`.

`SetWindowsHookExW` is called from a thread of the target process and targets
another thread of the same process, which is the documented case where
`lpfn` may point into the process itself. No DLL is injected. The mechanism was
verified with a two-thread harness: hook installed by thread A, fired on
thread B's `GetMessage`.

## Injection chain

1. Discover the target PID by executable name (`arma3_x64.exe` or
   `arma3server_x64.exe`) with a toolhelp snapshot. No handle is opened.
2. Open the shared-memory channel and read the image base.
3. Rewrite the payload. The stub stores the pinned **client** RVAs as 32-bit
   immediate displacements. The injector scans the stub for those exact
   little-endian values and substitutes the target profile's RVAs.
4. Preflight (fail closed). Before allocating anything the injector reads
   `[base + game_state_global]`, `[game_state + 0x298]`, the allocator
   interface and its vtable, and the game-value vtable. A wrong or stale
   profile throws here.
5. `ALLOC` RW for the SQF source and write it; `ALLOC` RWX for the stub, write
   the patched stub plus `{base, source, size, thread_id, user32 hooks}`,
   `FLUSH`, `EXEC`.
6. Poll the stub's status block for up to three seconds. Nothing is freed after
   `EXEC` was attempted: the hook proc lives in that allocation.

## The engine path the hook uses

Static evidence from the pinned build:

| RVA | Role |
| --- | --- |
| `0x22116A8` | world pointer |
| `0x208C080` | game-state object; `+0x298` script context, `+0x270` command registry |
| `0x20880C8` | allocator interface; vtable slot `+8` is `alloc(interface, size)` |
| `0x2EE2C0` | code-value constructor |
| `0x52E800` | handler registered under `spawn` |
| `0x1A901D8` | generic `GameValue` vtable |

`SqfHook`:

1. allocates `len + 17` with the engine allocator and writes an engine string:
   `+0x00` refcount `1`, `+0x04` `0`, `+0x08` `len + 1`, `+0x0C` `0`,
   `+0x10` the source, NUL-terminated. `+0x08`/`+0x10` match how the reference
   injector reads script text (`len` at `+8`, chars at `+0x10`).
2. allocates `0x88` and calls `code_ctor(rcx=object, rdx=game_state,
   r8=&string_pointer, r9=[game_state+0x270])`. `r8` is a pointer to the slot
   holding the string block, which is what the `compile` handler passes.
3. builds three `GameValue`s on its own stack (`vtable`, object) and calls
   `spawn_handler(rcx=out, rdx=game_state, r8=&null_value,
   r9=&code_value)`, exactly as the engine's own command wrapper does.
4. reports the result: `out + 8` non-null means the handler produced a script.

Status codes stored in the status block:

| Code | Meaning |
| --- | --- |
| `0` | dispatched |
| `1` | bad arguments |
| `2` | world pointer is null |
| `3` | allocator interface is null or its vtable is outside the image |
| `4` | engine allocation failed |
| `5` | spawn handler produced no script |
| `6` | script context unavailable |
| `7` | `SetWindowsHookExW` failed |

## Usage

```text
ScalpelAssist.exe --inject scripts\spawn_rabbits.sqf
ScalpelAssist.exe --inject scripts\spawn_rabbits.sqf --server
ScalpelAssist.exe --sqf scripts\spawn_rabbits.sqf
```

`--server` selects `arma3server_x64.exe` and `profile::server`. The injector
prints `INJECT_TARGET`, then either `INJECT_DONE`, `INJECT_HOOK_PENDING` or
`payload status N: <text>`.

## Rabbits

`createAgent` is server authoritative. `scripts/spawn_rabbits.sqf` tries it
locally first and, when the client refuses (agents come back `objNull`),
requests it from the server with `remoteExecCall ["createAgent", 2]`. The
server-side request is rejected unless the server's `CfgRemoteExec` allows
`createAgent`.

`scripts/spawn_rabbits_server.sqf` runs inside the dedicated server's own VM,
so `createAgent` is executed by the authority and replicates to clients without
`remoteExec`:

```text
ScalpelAssist.exe --inject scripts\spawn_rabbits_server.sqf --server
```

## Verification status

- Client and server headers build with `/W4 /WX`.
- The hook mechanism is verified with a local two-thread harness.
- The engine call sequence is derived from the pinned binary's own `compile`
  and `spawn` handlers; it has **not** been executed in game.
- The server profile RVAs are derived statically; `offsets_verified = false`.
- `diag_log` lines starting with `SCALPEL_INJECT` in the RPT are the in-game
  confirmation.
