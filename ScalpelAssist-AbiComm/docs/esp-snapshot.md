# ESP snapshot

Read-only AbiComm sampling, bound to the SHA-256 in build_profile.hpp.

IDA MCP 2026-11-26: 0x141130560 maps FastVehicles +7240, Vehicles +7440,
SlowVehicles +9056, VerySlowVehicles +9864. 0x1411340e0 traverses
VisibleNear/Far and InvisibleNear/Far at +8/+208/+408/+608. Collection
headers retain array +8/count +16. All ten resulting collections are sampled,
with address deduplication and collection/world identity checks.

Live ESP scans collection membership in short slices on its own thread in
assist mode. Changed collection headers are retried around the address copy.
Each presentation samples current positions between two reads of the camera
transform and checks the engine frame counter. A changed frame or transform
triggers a bounded retry. A missed presentation can retain the current image
for up to two 16 ms intervals.

Map scenery Land_*, ammo_*, destroyed objects and Logic are excluded by class name.
This filter is a class-name heuristic, not engine inheritance classification.

Live driver verification found fighters, tanks and B_engineer_F that were absent
from the former fast-object-only snapshot. Camera and position reads succeeded.
Labels use the existing entity type RString. Boxes remain fixed 1.8 m references;
occupants are not individually enumerated from crew seats.

--esp-check prints a read-only snapshot. --esp SECONDS runs just the read-only
ESP renderer without assist input or game writes. --assist also runs ESP.
esp.ini alongside the executable is reloaded every 250 ms while drawing.

## Additional stability fixes

Camera coherence is checked around its two short contiguous copies, after entity
sampling, rather than requiring the camera to remain unchanged through every
entity read. Simulation state pointer swaps retry per entity. A catalog scan
lasting longer than 750 ms no longer clears all tracked objects; identity and
fresh position checks remain per frame. Boxes retain a minimum 4 by 6 pixel
rectangle to prevent distant geometry rounding to zero width or height.

ScalpelControl.exe --start-assist starts a 600-second full session once the menu
bridge is ready; Stop and session logs use the regular launcher lifecycle.
