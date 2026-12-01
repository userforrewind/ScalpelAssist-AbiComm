if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["C_Boat_Civil_01_F",player modelToWorld [0,12,2],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] speedboat created=%1 type=%2",!isNull _v,typeOf _v];
};
