if (hasInterface && {!isNull player}) then {
 private _previous=missionNamespace getVariable ["TUL_massSpawn",scriptNull];
 if (!scriptDone _previous) then {terminate _previous};
 private _handle=[] spawn {
  while {hasInterface && {!isNull player}} do {
   private _a=random 360;
   private _r=8+random 25;
   private _p=player modelToWorld [sin _a*_r,cos _a*_r,0];
   createVehicleLocal ["Land_ToiletBox_F",_p,[],0,"NONE"];
   uiSleep 0.02;
  };
 };
 missionNamespace setVariable ["TUL_massSpawn",_handle];
 diag_log "[TulipeniMassSpawn] toilet started";
};
