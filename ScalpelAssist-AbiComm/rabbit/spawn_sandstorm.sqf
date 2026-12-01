if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["B_MBT_01_mlrs_F",player modelToWorld [0,12,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] sandstorm created=%1 type=%2",!isNull _v,typeOf _v];
};
