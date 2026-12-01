if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["B_Heli_Transport_01_F",player modelToWorld [0,12,2],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] ghosthawk created=%1 type=%2",!isNull _v,typeOf _v];
};
