if (hasInterface) then {
    if (!isNil "TUL_infiniteAmmoHandle") then { terminate TUL_infiniteAmmoHandle; };
    if (isNil "TUL_infiniteAmmoNextRefill") then { TUL_infiniteAmmoNextRefill = 0; };
    TUL_infiniteAmmoHandle = [] spawn {
        while {true} do {
            if (!isNull player && {vehicle player != player} && {diag_tickTime >= TUL_infiniteAmmoNextRefill}) then {
                private _v = vehicle player;
                _v setVehicleAmmo 1;
                if (typeOf _v == "I_Plane_Fighter_04_F" && {isClass (configFile >> "CfgWeapons" >> "weapon_HARMLauncher")} && {isClass (configFile >> "CfgMagazines" >> "magazine_Missile_HARM_x1")}) then {
                    private _harmCount = { _x == "magazine_Missile_HARM_x1" } count (_v magazinesTurret [-1]);
                    for "_i" from (_harmCount + 1) to 8 do {
                        _v addMagazineTurret ["magazine_Missile_HARM_x1", [-1], 1];
                    };
                    if (!("weapon_HARMLauncher" in (_v weaponsTurret [-1]))) then {
                        _v addWeaponTurret ["weapon_HARMLauncher", [-1]];
                    };
                };
                private _radarLoadouts = [
                    ["O_Plane_Fighter_02_F", "magazine_Missile_AA_R77_x1", "weapon_R77Launcher"],
                    ["O_Plane_CAS_02_dynamicLoadout_F", "magazine_Missile_AA_R77_x1", "weapon_R77Launcher"],
                    ["O_T_VTOL_02_infantry_F", "magazine_Missile_AA_R77_x1", "weapon_R77Launcher"],
                    ["I_Plane_Fighter_04_F", "magazine_Missile_AMRAAM_D_x1", "weapon_AMRAAMLauncher"],
                    ["B_Plane_CAS_01_dynamicLoadout_F", "magazine_Missile_AMRAAM_D_x1", "weapon_AMRAAMLauncher"]
                ];
                private _matches = _radarLoadouts select { (_x select 0) == typeOf _v };
                if (count _matches > 0) then {
                    private _loadout = _matches select 0;
                    private _magazine = _loadout select 1;
                    private _weapon = _loadout select 2;
                    if (isClass (configFile >> "CfgWeapons" >> _weapon) && {isClass (configFile >> "CfgMagazines" >> _magazine)}) then {
                        private _radarCount = { _x == _magazine } count (_v magazinesTurret [-1]);
                        for "_i" from (_radarCount + 1) to 8 do {
                            _v addMagazineTurret [_magazine, [-1], 1];
                        };
                        if (!(_weapon in (_v weaponsTurret [-1]))) then {
                            _v addWeaponTurret [_weapon, [-1]];
                        };
                    };
                };
                TUL_infiniteAmmoNextRefill = diag_tickTime + 30;
            };
            uiSleep 0.20;
        };
    };
    diag_log "[TulipeniAmmo] vehicle ammo refill limited to once per 30 seconds";
    systemChat "Vehicle ammo refill: at most once per 30 seconds";
};
