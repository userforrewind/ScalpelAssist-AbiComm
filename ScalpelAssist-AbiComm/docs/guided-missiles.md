# Guided missile backend, revision 2026-11-26.guided-missile-16

## Implemented

The launch path no longer requires a Xi'an carrier or the weapon name
missiles_SCALPEL. It uses the selected weapon at the local crew station,
stable selection, existing sensor/reticle target, and original parent/instigator
ownership checks. Tank crew station reads were observed live for
B_T_AFV_Wheeled_01_cannon_F / up_cannon_F with cannon_120mm.

After a launch, point control is supported for the pinned build's native
Missile class (vtable RVA 0x1c289d0) when its ammunition type exposes
manualControl or missileLockSystem. Class-name strings are not allowlists.
Native object-guided missiles retain their matching native target; the backend
does not erase reference-counted target objects to force point control.
Unknown layouts or ammo lacking guidance capability do not receive point writes.

The forecast reads live motor parameters and now handles a nonzero ignition
countdown, rather than assuming Scalpel's zero initTime. Motor force scale and
terminal settings remain the existing values. Air targets retain the existing
direct-phase handling, receding forecast and terminal correction.

## Evidence

Direct IDA MCP on the pinned Arma executable:
- 0x140e31d70: Missile constructor, common object vtable and motor fields;
  +0x740 receives type initTime, +0x744 thrustTime, +0x748 thrust.
- 0x140e3ca40: native point capability, no native object target and either
  type +0x3d5 (manualControl) or +0x3dc (missileLockSystem), nonzero point.
- 0x140e36ab0: native object target has priority over the point path;
  phase 2 uses positionToFollow, other phases evaluate native target/point.
- 0x140e3b8f0: native guidance-phase dispatcher; shared engine logic.

The per-instance script-control byte remains the existing +0x77a backend.
No new driver, mapper or raw native-reference writes are introduced.

## Verification and limits

--self-test passes, including a non-Scalpel tank-ATGM fixture, unsupported
capability/layout rejection, lease ownership/release, delayed-ignition thrust
gating, analytic 2-second ignition delay plus 5-second acceleration intercept,
and all existing ESP / Scalpel regressions.

A 3-second read-only live tank probe returned 193 samples without discards.
It validates local vehicle/actor and crew weapon discovery, not hit accuracy.
No live guided launch or aircraft/helicopter impact was verified in this change.
The tank ATGM fixture name is a test input, not proof of that exact live ammo.

F8 fires the CURRENTLY selected weapon once. This implementation validates
projectile guidance capability after the native projectile spawns. Select a
guided round first: a cannon's weapon name alone does not identify its magazine.
A shell/unsupported rocket is not converted to a guided missile. Native Rocket
layouts, exotic mod subclasses and infantry launcher weapon-state discovery
are not established by the current vehicle-station evidence.

Existing speed/range/horizon limits remain in build_profile.hpp: 1000 km/h
(target limit), 6000 m and 28 s. The longitudinal forecast does not model all
turn limits, seeker behavior or target maneuvers; perfect hits are not guaranteed.

## Diagnosis

--weapon-check is a read-only check of local references, selected weapon and,
if present, the sampled own missile's motor/guidance phase. --probe N also
logs AMMO_CAPABILITY on missile changes: exact class, point capability,
init/burn times and native target. Session logs retain GUIDE_END reasons,
MISSILE_ATTACHED, FORECAST_MODE and nearest_distance_m. A disappearing missile
or small nearest distance does not on its own prove a hit.
