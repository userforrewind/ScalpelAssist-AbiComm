# SQF executor (pinned Arma 3 x64 build)

The client accepts `--sqf path\to\script.sqf`. It reads at most 65,280 bytes,
checks the pinned EXE hash, discovers the game PID, and uses only the
`NaCoreFilter` shared-memory driver for game memory operations. No game process
handle is opened in this path. The driver is unchanged.

The payload calls the engine allocator, creates an engine string, constructs a
code value, and calls the SQF `spawn` handler. It is launched with the driver's
`ALLOC`, `WRITE`, `FLUSH`, and `EXEC` commands. The entry function only installs
a message hook on the game thread and returns; the engine dispatch runs inside
that hook, on the thread the engine expects. Nothing is freed after `EXEC` was
attempted, because the hook proc lives in that allocation.

Static evidence from the SHA-256 pinned in `build_profile.hpp`:

| RVA | Observation |
| --- | --- |
| `0x20880C8` | Allocator interface pointer; vtable slot `+8` allocates. |
| `0x208C080` | Game-state object; initialization calls the command registry at `0x2D2A70`. |
| `0x22116A8` | World pointer, already used by the client. |
| `0x2E4F90` | Handler registered under `compile`. |
| `0x2EE2C0` | Code-value constructor called by the `compile` handler. |
| `0x52E800` | Handler registered under `spawn`; creates a VM and registers it. |
| `0x1A901D8` | GameValue wrapper vtable used by both handlers. |
| `world + 0x1A78` | Script list updated by the registration routine at RVA `0x1113040`. |

`sqf_payload.asm` is the payload source. Run `tools/build-sqf-payload.ps1` after
changing it to regenerate `sqf_payload_bytes.hpp` (requires MSVC and Python
`pefile`). The project build uses the generated header and does not invoke MASM.

The remote execution and Arma thread-safety behavior have not been tested in
game. The payload is tied to the pinned binary and must not be used with a
different EXE hash.

`scripts/spawn_rabbits.sqf` requests ten server-owned `Rabbit_F` agents near
the player through `remoteExecCall ["createAgent", 2]`. The server must allow
remote execution of `createAgent` in `CfgRemoteExec`; otherwise Arma rejects
the request. `SQF_DISPATCHED` only confirms that the remote payload returned,
not that the server created the rabbits.
