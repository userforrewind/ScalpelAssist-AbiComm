if (hasInterface && {!isNull player} && {vehicle player == player}) then {
 private _pos = getPosATL player;
 _pos set [2, 500];
 private _v = createVehicle ["B_Plane_CAS_01_dynamicLoadout_F", _pos, [], 0, "CAN_COLLIDE"];
 if (!isNull _v) then {
  _v setDir (getDir player);
  _v setPosATL _pos;
  if (isClass (configFile >> "CfgWeapons" >> "weapon_AMRAAMLauncher") && {isClass (configFile >> "CfgMagazines" >> "magazine_Missile_AMRAAM_D_x1")}) then {
   for "_i" from 1 to 8 do {
    _v addMagazineTurret ["magazine_Missile_AMRAAM_D_x1", [-1], 1];
   };
   _v addWeaponTurret ["weapon_AMRAAMLauncher", [-1]];
  } else {
   diag_log "[TulipeniVehicle] AMRAAM D weapon or magazine class unavailable";
  };
  player moveInDriver _v;
  if (vehicle player == _v) then {
   _v setVelocityModelSpace [0, 150, 0];
  } else {
   deleteVehicle _v;
  };
 };
 diag_log format ["[TulipeniVehicle] wipeout airborne=%1 boarded=%2 type=%3", !isNull _v, vehicle player == _v, typeOf _v];
};
