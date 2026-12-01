// Rabbit spawn through the injected script VM.
// Runs once per execution: the guard global makes repeated runs cheap.
if (isNil "SCALPEL_RABBITS") then {
    SCALPEL_RABBITS = 1;
    private _origin = getPosATL player;
    private _local = 0;
    for "_i" from 1 to 10 do {
        private _a = createAgent ["Rabbit_F", _origin vectorAdd [(random 14) - 7, (random 14) - 7, 0], [], 0, "CAN_COLLIDE"];
        if (!isNull _a) then { _local = _local + 1; };
    };
    if (_local == 0) then {
        for "_i" from 1 to 10 do {
            ["Rabbit_F", _origin vectorAdd [(random 14) - 7, (random 14) - 7, 0], [], 0, "CAN_COLLIDE"] remoteExecCall ["createAgent", 2];
        };
    };
    hint format ["SCALPEL rabbits: %1 local, %2 server-requested", _local, 10 - _local];
    diag_log format ["SCALPEL_INJECT rabbits local=%1 origin=%2", _local, _origin];
};
