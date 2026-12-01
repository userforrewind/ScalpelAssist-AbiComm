if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["O_TRUCK_02_MRL_F",player modelToWorld [0,12,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniVehicle] zamakmrl created=%1 type=%2",!isNull _v,typeOf _v];
};
