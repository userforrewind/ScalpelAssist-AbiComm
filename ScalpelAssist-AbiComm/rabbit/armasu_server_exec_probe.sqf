if (!hasInterface || {isNull player}) exitWith {
    diag_log "[ARMASU_ServerHunter] player_not_ready";
};
player setVariable ["PG_result", nil];
private _position = player modelToWorld [0, 12, 0];
private _source = format [
    'private _class = "B_MRAP_01_F"; private _ok = isClass (configFile >> "CfgVehicles" >> _class); private _vehicle = objNull; if (_ok) then {_vehicle = createVehicle [_class, %1, [], 0, "NONE"]}; ["RU2_SERVER_HUNTER", isServer, _ok, !isNull _vehicle, if (isNull _vehicle) then {""} else {netId _vehicle}]',
    _position
];
diag_log format ["[ARMASU_ServerHunter] request_sent position=%1", _position];
(compile _source) remoteExecCall ["kgpz7s", 2];
[] spawn {
    private _deadline = diag_tickTime + 10;
    private _nextBeat = diag_tickTime + 1;
    waitUntil {
        if (diag_tickTime >= _nextBeat) then {
            _nextBeat = diag_tickTime + 1;
            diag_log format [
                "[ARMASU_ServerHunter] alive t=%1 result=%2",
                round diag_tickTime,
                !isNil {player getVariable "PG_result"}
            ];
        };
        !isNil {player getVariable "PG_result"} || {diag_tickTime > _deadline}
    };
    private _result = player getVariable ["PG_result", nil];
    if (isNil "_result") then {
        diag_log "[ARMASU_ServerHunter] timeout_no_result";
    } else {
        diag_log format ["[ARMASU_ServerHunter] raw_result=%1", _result];
        player setVariable ["PG_result", nil];
    };
};
