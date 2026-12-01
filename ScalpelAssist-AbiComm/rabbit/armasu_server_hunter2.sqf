if (!hasInterface || {isNull player}) exitWith {
    diag_log "[ARMASU_ServerH2] player_not_ready";
};
[] spawn {
    private _wait = {
        params ["_tag", "_secs"];
        private _deadline = diag_tickTime + _secs;
        private _next = diag_tickTime + 1;
        waitUntil {
            if (diag_tickTime >= _next) then {
                _next = diag_tickTime + 1;
                diag_log format ["[ARMASU_ServerH2] %1 alive t=%2", _tag, round diag_tickTime];
            };
            !isNil {player getVariable "PG_result"} || {diag_tickTime > _deadline}
        };
        private _r = player getVariable ["PG_result", "TIMEOUT"];
        player setVariable ["PG_result", nil];
        diag_log format ["[ARMASU_ServerH2] %1 result=%2", _tag, _r];
    };
    player setVariable ["PG_result", nil];
    diag_log "[ARMASU_ServerH2] ping_sent";
    (compile '["PING", isServer, clientOwner]') remoteExecCall ["kgpz7s", 2];
    ["ping", 5] call _wait;
    private _pos = player modelToWorld [0, 12, 0];
    private _src = format [
        'private _v = createVehicle ["B_MRAP_01_F", %1, [], 0, "NONE"]; ["HUNTER", isServer, !isNull _v, if (isNull _v) then {""} else {netId _v}, typeOf _v]',
        _pos
    ];
    diag_log format ["[ARMASU_ServerH2] hunter_sent pos=%1", _pos];
    (compile _src) remoteExecCall ["kgpz7s", 2];
    ["hunter", 10] call _wait;
};
