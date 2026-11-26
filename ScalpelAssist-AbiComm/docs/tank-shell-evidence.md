# Ordinary tank shell: IDA evidence

Date: 2026-11-26. Static target: `C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3_x64.exe`; IDA MCP health reported imagebase `0x140000000`, auto-analysis and Hex-Rays ready. This note records static disassembly evidence unless explicitly labeled as a live observation from the parent agent.

## Confirmed class identity

- RTTI strings present in the image include `.?AVShotShell@@` at VA `0x14214baa0`, `.?AVShotBullet@@` at `0x14214def8`, and `.?AVMissile@@` at `0x14214ded8`.
- IDA `xrefs_to(0x141c23590)` returned a reference from `sub_140E32750` at `0x140E3277B`.
- Decompilation of `sub_140E32750` stores `&ShotShell::vftable` into `a1`, `a1+0x18`, and `a1+0x30`. Thus `0x141c23590` is the ordinary `ShotShell` vtable used by that constructor path (RVA `0x1c23590`).
- IDA `xrefs_to(0x141c25fc0)` returned `sub_140E324F0`; that constructor calls `sub_140E32750` then writes `&ShotBullet::vftable` at the same three subobject offsets. The two classes are distinct; do not substitute `ShotBullet`/`Missile` offsets for `ShotShell`.
- `sub_140E32750` initializes/configures the `ShotShell` object. It accesses data reached through its `a2` parameter and copies configuration values into offsets including `a1+0x63c`, `+0x63c..+0x650`, `+0x740` etc. These are constructor/config fields, not established position/velocity fields.
- Vtable slot 24 (`0x141c23650`) points to `sub_140E4DD00`, which returns constant `1888` (likely object-size query; interpretation is not needed for field offsets). Slots 25 and 26 point to `sub_140D72690` and `sub_140E39920`; the former checks several fixed config-field addresses, the latter returns `&unk_1420BC390`.

## Live candidate observation (reported by parent; not independently acquired here)

The parent reports a live ordinary fast projectile candidate with runtime vtable VA `0x7ff62a243590`, runtime module base `0x7ff628620000`, mapping to IDA VA `0x141c23590` / RVA `0x1c23590` (`ShotShell`). Parent reports state pointer at object `+0xd0`, position at `+0x2c`, velocity at `+0x54`, moving approximately 850–1213 m/s in the selected capture. A separate `ShotBullet`-class capture candidate was reported at RVA `0x1c25fc0`, around 370–397 m/s. These runtime measurements are not proof that a write is safe or that `+0x54` is the simulation-authoritative velocity.

## Still unproven / write decision

- No static proof yet that `ShotShell` simulation or collision reads velocity from `object+0x54` versus the state object at `+0xd0`.
- No confirmed parent/instigator/owner field offset or lifetime semantics.
- No identified simulation-update function writing/reading the candidate velocity field, and no verified collision-path use of the same storage.
- IDA `xrefs_to` on RTTI type-descriptor string addresses returned no xrefs; that is insufficient evidence to infer an offset or vtable hierarchy.
- Therefore a reliable ordinary-shell velocity write through AbiComm is **not yet proven by this static investigation**. The runtime candidate can guide focused follow-up, but these observations alone do not establish safe writing.

## MCP calls used

`server_health`, `tools/list`, `find_regex`, `xrefs_to`, `decompile`, `get_bytes`, and IDA `py_eval` for vtable slots. The `Bullet` scripting-registry string resolved only to registry initialization, not the engine projectile class. No driver/mapper was started and no game process was stopped.

## Vtable comparison and focused virtual methods

A direct IDA Python read of 128 qword entries at `ShotShell` vtable `0x141c23590` and `ShotBullet` vtable `0x141c25fc0` showed differences at slots 0, 24, 25, 26, 112, 120 and 124. This confirms shared base behavior with distinct overrides; it does not identify velocity storage.

- `ShotShell` slot 112 -> `sub_140E550D0` (large handler; not fully analyzed).
- `ShotShell` slot 120 -> `sub_140E56140`, which calls `sub_1412100F0`, then accesses object-relative `+0x178`, `+0x170`, `+0x4d0`, and `+0x4d0`-referenced config data. No `+0x54` or owner field is shown in this method.
- `ShotShell` slot 124 -> `sub_140E5E010`, which calls `sub_141214A60`; if a config flag is active, stores vectors at `a1+0x4d4` and `a1+0x4e0` and reads `a1+0x4d0`. This is a config-dependent virtual operation, not established primary kinematic state.
- `ShotShell` slot 24 -> `sub_140E4DD00`, returns 1888.
- `ShotShell` slot 25 -> `sub_140D72690`, checks fixed config symbol addresses.
- `ShotShell` slot 26 -> `sub_140E39920`, returns `&unk_1420BC390`.

These examined slots do not establish the reported runtime `+0x54` velocity member as simulation-authoritative. No vtable function or collision reader tying that offset to physics has yet been identified.


## Subsequent implementation and live verification

The earlier unresolved conclusions above describe the initial static pass, not
the final result. Root decompiled base Shot constructor 0x140e32260: ShotShell
0x140e32750 calls it, and it initializes +0x5b8 from init a2[1] using 0x140140b70,
and +0x5c8 from a2[2] using 0x140140c60. During the controlled live session,
these wrappers resolved through +8 to the current firing tank and crew actor.
The backend checks both references, class/type, world and simulation state
immediately before each 12-byte write.

The experimental --tank-shell mode writes engine-order velocity [x,z,y] into
ShotShell's current object+0xd0 state at +0x54. It never changes position, shared
ammo definitions, the driver, native target references or mouse input. It keeps
current speed and limits turning to 1.5 radians/second. Each shell pins the
selected air target independently when acquired while fire is held; later
selection changes do not retarget that shell. Focus loss suspends writes.
A shell stops receiving writes after identity loss, disappearance, implausible
motion, missed sample interval >100ms, invalid target, or out-of-range state.

First live run: dist-tank-shell/steering-live.log recorded 47 throttled steering
log entries (one per 20 writes). Second run in dist-tank-shell-check recorded
19 throttled entries and 3 acquisitions at the time of review. Subsequent
nonzero displacement vectors aligned with the prior velocity command near 1.0;
observed velocity aligned with the command at 0.999999..1. The player explicitly
confirmed that trajectory changes were visible. These are live verification of
steering, not proof of hits or guaranteed interception. Zero-displacement samples
were also recorded during paused/stationary engine updates and do not prove
physical movement. Relevant files: steering-verify.log and verification-summary.json.

Release x64 and full --self-test passed. Dedicated mathematical tests cover a
moving target, preserved speed, bounded turn, stale dt and unreachable target.
No claim of independent tests for every runtime identity branch is made.

Limits: only the pinned native ShotShell class (RVA0x1c23590), selected known
Air target vtables, 6000m range, 20s prediction horizon and <=3000m/s shell
speed. Gun-specific drag and full collision/hit outcome are not predicted.
This mode is explicit CLI --tank-shell SECONDS (1..600) and does not enable
itself in ordinary --assist or change missile guidance. Working verification
binary: dist-tank-shell-check/ScalpelAssist.exe. No mouse calibration needed.

## Kinematic state chain (static evidence)

- `ShotShell` inherits the `Entity` state accessor. Its vtable byte offset `+0x1A8` is `sub_140E711C0`; it returns `*(object+0xD0)` when no history interpolation is selected, or `sub_140E63C20(object)` when interpolation is active. `sub_140E63C20` returns the interpolated visual state stored at `object+0x1A0` after invoking the object's virtual interpolation routine at byte offset `+0x1A0` (function pointer offset 416).
- `ShotShell` vtable byte offset `+0x488` is `sub_140203500`. Its body returns `*(object+0xD0)+0x54`, i.e. a pointer to three contiguous `float`s inside the EntityVisualState. This is a direct native getter, not an inferred offset from an unrelated missile.
- This getter is used as velocity in the target-leading calculation `sub_140E36AB0`: it calls the target object's virtual at byte offset `+0x488`, multiplies the returned 3-vector by estimated time-to-intercept, and adds that displacement to the target position before producing the aim vector. The same Entity getter ABI (`+0x488`) is inherited by ShotShell, so the shell's `state+0x54` is the engine velocity vector.
- `EntityVisualState` is confirmed by RTTI `.?AVEntityVisualState@@` and vtable `0x141b3b400`. Its constructor `sub_140E51CC0` calls `ObjectVisualState` initialization, sets its own vtable, and zeroes extension fields at `+0x50..+0x74`, including `+0x54..+0x5C`. Its copy constructor `sub_14066D730` copies these exact extension fields. Interpolator `sub_140E6A0E0` writes the blended 3-vector at `a5+0x54,+0x58,+0x5C` from source states `a1/a3` and the interpolation factor. Thus the member is part of the engine's EntityVisualState/copy/interpolation data path, rather than an app-only cache.
- `sub_140E36AB0` independently reads a Shot state through its `+0xD0` pointer and uses floats `[11..13]` (byte offsets `+0x2C..+0x34`) as the shell origin position. Vtable getter `+0x488` returning `state+0x54` is the corresponding velocity field. The getter may return an interpolated visual state through the separate state accessor `+0x1A8`; the raw getter itself uses current state `object+0xD0`.

## Parent / instigator initialization chain

- `Shot::sub_140E32260(object, initArgs)` delegates Entity initialization to `sub_140E50850`, then sets member `object+0x5B8` using `sub_140140B70(..., initArgs[1])` and `object+0x5C8` using `sub_140140C60(..., initArgs[2])`. `ShotShell::sub_140E32750` calls this base constructor, so both members are inherited by ShotShell.
- The two helpers retain/reference their supplied actor-like arguments in reference wrappers; the first helper also preserves its source object in the wrapper's `+8` field. This establishes the constructor slots and storage locations but the static call alone does not name which slot means parent versus instigator.
- In the live capture/writer checks reported by the parent agent, the `+0x5B8` wrapper's `+8` target matched the active tank and the `+0x5C8` reference's `+8` target matched the current crew actor. The parent reports that this comparison passed for ordinary ShotShell objects. This runtime mapping names the two inherited references as parent/launcher and instigator/crew for this observed shot path.
- `sub_140E47520` reconstructs a six-pointer shell init packet from an existing shot: packet entries 1/2 come from the existing object's `+0x5B8/+0x5C8` wrappers, dereferencing each `+8`, then it passes the packet to `sub_140E3CAA0` to spawn a derived shot. This confirms the references are propagated when creating subsequent shots.

## Static and live write interpretation

The static chain confirms `object+0xD0 -> EntityVisualState` and the native velocity accessor `object.vtable[0x488/8] -> state+0x54`. The parent reports that a live test's bounded writes to `state+0x54` caused direction changes across multiple ShotShells while their speeds continued to evolve. This is consistent with writing the native velocity vector. Static analysis alone does not prove any write is race-free against simulation; the runtime steering log supplies behavior evidence for this build/session.
