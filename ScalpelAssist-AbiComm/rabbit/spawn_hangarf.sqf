if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["Land_Hangar_F",player modelToWorld [0,18,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniObject] hangarf created=%1 type=%2",!isNull _v,typeOf _v];
};
