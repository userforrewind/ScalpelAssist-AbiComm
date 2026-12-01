if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["B_Quadbike_01_F",player modelToWorld [0,12,2],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] quadbike created=%1 type=%2",!isNull _v,typeOf _v];
};
