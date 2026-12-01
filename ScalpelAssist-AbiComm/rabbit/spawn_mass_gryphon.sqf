if (hasInterface && {!isNull player}) then {
 private _previous=missionNamespace getVariable ["TUL_massSpawn",scriptNull];
 if (!scriptDone _previous) then {terminate _previous};
 private _handle=[] spawn {
  while {hasInterface && {!isNull player}} do {
   private _a=random 360;
   private _r=20+random 180;
   private _p=player modelToWorld [sin _a*_r,cos _a*_r,2];
   private _v=createVehicleLocal ["B_Plane_Fighter_01_F",_p,[],0,"CAN_COLLIDE"];
   if (!isNull _v) then {_v setDir (random 360)};
   uiSleep 0.02;
  };
 };
 missionNamespace setVariable ["TUL_massSpawn",_handle];
 diag_log "[TulipeniMassSpawn] gryphon started";
};
