if (!hasInterface || {isNull player}) exitWith {
    diag_log "[ARMASU_ShopHunter] player_not_ready";
};

[] spawn {
    private _tag = "[ARMASU_ShopHunter]";
    private _say = {
        params ["_msg"];
        diag_log format ["%1 %2", _tag, _msg];
    };

    // Ground vehicle database actually used by the shop.
    private _db = kgh30g get kgbbq4 get "database";
    private _idx = -1;
    {
        if ((_x select 0) == "Hunter") exitWith {_idx = _forEachIndex;};
    } forEach _db;
    if (_idx < 0) exitWith {["db_lookup_failed"] call _say;};

    private _entry = _db select _idx;
    private _name = _entry select 0;
    private _class = call (_entry select 1);
    private _price = call (_entry select 6);
    private _type = _entry select 11;
    private _sell = _entry call kg0z5d;
    ["db_entry idx=%1 name=%2 class=%3 price=%4 type=%5 sell=%6 money=%7",
        _idx, _name, _class, _price, _type, _sell, kg9dc7] call {
        params ["_fmt"];
        diag_log format ([_tag, " "] + [_fmt, _this]);
    };

    // Mirror exactly what the shop's buy button does (see _c_fl_playerVON.sqf).
    private _request = createHashMapFromArray [
        ["player", player],
        ["name", _name],
        ["type", _type],
        ["class", _class],
        ["tab", kgbbq4],
        ["price", _price],
        ["sell_price", _sell]
    ];
    _request set ["flags", call kgh1na];
    _request set ["gunners", []];
    _request set ["passengers", []];

    kgldnf = _request;
    kgmkgy = createHashMapFromArray [
        ["time", diag_tickTime],
        ["price", _price],
        ["vehicle_name", _name],
        ["vehicle_type", _type]
    ];
    kgs88d = [_request, side group player, _type];
    ["sending kgs88d price=%1 money=%2"] call _say;
    publicVariableServer "kgs88d";

    // Watch what the server sends back.
    "kgu4fa" addPublicVariableEventHandler {
        private _v = (_this select 1) param [1, objNull];
        diag_log format ["[ARMASU_ShopHunter] kgu4fa vehicle=%1 type=%2", !isNull _v, if (isNull _v) then {""} else {typeOf _v}];
    };
    "kgm4l8" addPublicVariableEventHandler {
        private _v = _this select 1;
        diag_log format ["[ARMASU_ShopHunter] kgm4l8 vehicle=%1 type=%2", !isNull _v, if (isNull _v) then {""} else {typeOf _v}];
    };

    private _deadline = diag_tickTime + 20;
    private _nextBeat = diag_tickTime + 2;
    waitUntil {
        if (diag_tickTime >= _nextBeat) then {
            _nextBeat = diag_tickTime + 2;
            diag_log format ["%1 alive t=%2 money=%3 purchases=%4", _tag, round diag_tickTime, kg9dc7, count kg53lp];
        };
        diag_tickTime > _deadline
    };
    private _found = kg53lp select {typeOf _x == "B_MRAP_01_F" || {typeOf _x == "B_T_MRAP_01_F"}};
    ["done purchased=%1 hunter_total=%2"] call _say;
    diag_log format ["%1 result=%2", _tag, _found apply {[typeOf _x, netId _x, getPos _x]}];
};
