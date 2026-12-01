private _handle=missionNamespace getVariable ["TUL_massSpawn",scriptNull];
if (!scriptDone _handle) then {terminate _handle};
missionNamespace setVariable ["TUL_massSpawn",scriptNull];
diag_log "[TulipeniMassSpawn] stopped";
