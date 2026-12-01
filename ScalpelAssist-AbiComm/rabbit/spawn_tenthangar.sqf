if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["Land_TentHangar_V1_F",player modelToWorld [0,18,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniObject] tenthangar created=%1 type=%2",!isNull _v,typeOf _v];
};
