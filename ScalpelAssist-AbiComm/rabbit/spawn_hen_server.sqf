if (!hasInterface || {isNull player}) exitWith {
    diag_log "[ARMASU_ServerHen] player_not_ready";
};
player setVariable ["PG_result", nil];
private _position = player modelToWorld [0, 3, 0];
private _source = format [
    'private _class = "Hen_random_F"; private _ok = isClass (configFile >> "CfgVehicles" >> _class); private _hen = objNull; if (_ok) then {_hen = createAgent [_class, %1, [], 0, "NONE"]}; ["RU2_SERVER_HEN", isServer, _ok, !isNull _hen, if (isNull _hen) then {""} else {netId _hen}]',
    _position
];
diag_log format ["[ARMASU_ServerHen] request_sent position=%1", _position];
(compile _source) remoteExecCall ["kgpz7s", 2];
[] spawn {
    private _deadline = diag_tickTime + 8;
    waitUntil {
        sleep 0.1;
        !isNil {player getVariable "PG_result"} || {diag_tickTime > _deadline}
    };
    private _result = player getVariable ["PG_result", nil];
    if (isNil "_result") then {
        diag_log "[ARMASU_ServerHen] timeout_no_result";
    } else {
        diag_log format ["[ARMASU_ServerHen] raw_result=%1", _result];
        player setVariable ["PG_result", nil];
    };
};
