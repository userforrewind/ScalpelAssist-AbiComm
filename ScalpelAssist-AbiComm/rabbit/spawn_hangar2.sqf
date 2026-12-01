if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["Land_Hangar_2",player modelToWorld [0,18,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniObject] hangar2 created=%1 type=%2",!isNull _v,typeOf _v];
};
