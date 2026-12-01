/* ScalpelAssist: local-mission rabbit spawner.
   The script is intended for a mission/session where the caller is allowed
   to execute SQF. It creates eight ambient rabbits around the local player. */
private _count = 8;
private _radius = 12;
private _created = 0;

if (isNull player) exitWith { diag_log "SCALPEL_SQF rabbits: no local player"; };

for "_i" from 1 to _count do {
    private _angle = random 360;
    private _distance = 3 + random (_radius - 3);
    private _pos = player getPos [_distance, _angle];
    _pos set [2, 0];
    private _rabbit = createAgent ["Rabbit_F", _pos, [], 0, "CAN_COLLIDE"];
    if (!isNull _rabbit) then {
        _rabbit setDir (random 360);
        _created = _created + 1;
    };
};

diag_log format ["SCALPEL_SQF rabbits: created=%1", _created];
