# Aircraft ShotBullet correction

Explicit feature: [esp] bullets=1 in esp.ini, exposed in the menu alongside
missiles/shells/ESP. Shells and bullets can be enabled independently. The aircraft
bullet path accepts only the pinned ShotBullet vtable RVA 0x1c25fc0 and known
Air carrier vtables. State/ownership are inherited from native ShotShell/Shot;
see tank-shell-evidence.md for constructors and velocity getter evidence.

Own parent/instigator wrappers, type, class, current state and world are checked
before a 12-byte AbiComm state velocity write. No mouse movement, shared ammo
changes or position teleports. Steering preserves speed, uses measured target
motion/acceleration and native model aimPos. Impact-like changes stop control.

Acquisition requires held LMB and an airborne target. T under the reticle pins
that target for future shots; secondary/native weapon target is also accepted.
The pin survives camera movement, clears on changed world/actor, changed target
identity or death, and can be replaced by selecting another target. Each acquired
projectile retains its target independently. Existing primary fallback remains.

Logs: PROJECTILE_TARGET_PINNED, PROJECTILE_KIND ShotBullet, SHELL_ACQUIRED,
SHELL_STEER (legacy shared controller log prefix), SHELL_IMPACT_RELEASE.

Compiled C++/C# and existing --self-test passed. Tank Shell live steering was
verified earlier. This extension's live ShotBullet writes and hit accuracy still
require a firing test in an aircraft. Not every aircraft gun uses ShotBullet;
ShotShell ammunition continues through the separate shells toggle. Approximate
speed limit 150..3000m/s and target range 6000m are inherited from the scanner
and controller. Unknown projectile layouts are ignored.
