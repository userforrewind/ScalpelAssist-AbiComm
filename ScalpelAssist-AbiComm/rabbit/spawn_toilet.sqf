if (hasInterface && {!isNull player}) then {
 private _v=createVehicle ["Land_ToiletBox_F",player modelToWorld [0,8,0],[],0,"CAN_COLLIDE"];
 _v setDir (getDir player);
 diag_log format ["[TulipeniFunny] toilet created=%1 type=%2",!isNull _v,typeOf _v];
};
