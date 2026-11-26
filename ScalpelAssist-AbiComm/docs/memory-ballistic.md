# Ordinary projectile memory path

The `--memory-ballistic SECONDS` mode is an explicit diagnostic gate. It scans fast-entity candidates while fire is held and a target is selected, computes the existing kinematic lead, and emits the candidate address, vtable, simulation-state address, position, velocity, and rejection reason. It performs zero writes and never calls `SendInput`.

The pinned IDA database is `arma3_x64.exe.i64` at imagebase `0x140000000`. The only projectile layout confirmed in the available evidence is the guided `Missile` class. `sub_140E31D70` installs the `Missile` vtable at object offset `0x0`, initializes motor fields at `0x740..0x750`, creates the target reference at `0x758`, and initializes the guided point at `0x780..0x794`. The existing `build_profile.hpp` values for `0x5b8` and `0x5c8` are used only by the already-confirmed guided identity path.

The live `tank-inspect.csv` capture confirms a `gatling_30mm_VTOL_02` shot with moving position and velocity samples. It does not contain an ordinary-projectile vtable or a field write trace. The available IDA evidence does not prove that ordinary 30 mm/minigun objects share the guided offsets, nor does it prove a writable direction or velocity field. `ordinary_projectile_layout_verified` therefore remains `false`, and the runtime reports `layout_unconfirmed` or `owner_fields=unconfirmed` instead of guessing.

The fixture suite covers moving-target lead, the explicit writer gate, ownership mismatch, despawn, non-finite and range rejection, and release rollback. Existing guided-missile point control, ESP, mapper, and driver paths are unchanged.
