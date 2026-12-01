if (hasInterface && {!isNull player} && {vehicle player == player}) then {
 private _pos = getPosATL player;
 _pos set [2, 500];
 private _v = createVehicle ["O_Plane_CAS_02_dynamicLoadout_F", _pos, [], 0, "CAN_COLLIDE"];
 if (!isNull _v) then {
  _v setDir (getDir player);
  _v setPosATL _pos;
  if (isClass (configFile >> "CfgWeapons" >> "weapon_R77Launcher") && {isClass (configFile >> "CfgMagazines" >> "magazine_Missile_AA_R77_x1")}) then {
   for "_i" from 1 to 8 do {
    _v addMagazineTurret ["magazine_Missile_AA_R77_x1", [-1], 1];
   };
   _v addWeaponTurret ["weapon_R77Launcher", [-1]];
  } else {
   diag_log "[TulipeniVehicle] R-77 weapon or magazine class unavailable";
  };
  player moveInDriver _v;
  if (vehicle player == _v) then {
   _v setVelocityModelSpace [0, 150, 0];
  } else {
   deleteVehicle _v;
  };
 };
 diag_log format ["[TulipeniVehicle] neophron airborne=%1 boarded=%2 type=%3", !isNull _v, vehicle player == _v, typeOf _v];
};
