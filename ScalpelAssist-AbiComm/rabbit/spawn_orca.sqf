if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["O_Heli_Light_02_dynamicLoadout_F",player modelToWorld [0,12,2],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] orca created=%1 type=%2",!isNull _v,typeOf _v];
};
