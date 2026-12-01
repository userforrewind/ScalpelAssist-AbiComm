if (!hasInterface || {isNull player}) exitWith {
    diag_log "[ARMASU_ServerPing] player_not_ready";
};
player setVariable ["PG_result", nil];
diag_log "[ARMASU_ServerPing] request_sent";
(compile '["RU2_SERVER_PING", isServer, clientOwner]') remoteExecCall ["kgpz7s", 2];
[] spawn {
    private _deadline = diag_tickTime + 6;
    waitUntil {
        !isNil {player getVariable "PG_result"} || {diag_tickTime > _deadline}
    };
    private _result = player getVariable ["PG_result", nil];
    if (isNil "_result") then {
        diag_log "[ARMASU_ServerPing] timeout_no_result";
    } else {
        diag_log format ["[ARMASU_ServerPing] raw_result=%1", _result];
        player setVariable ["PG_result", nil];
    };
};
