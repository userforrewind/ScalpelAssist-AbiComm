/* Server-side rabbit spawner for ScalpelAssist.
 *
 * This script is executed by the dedicated server's own script VM after the
 * injector has run the engine "spawn" handler inside arma3server_x64.exe. It
 * therefore needs no remoteExec and is not subject to CfgRemoteExec: the
 * server is creating the agents itself, as the authority.
 *
 * createAgent is server-authoritative for Rabbit_F, so the animals replicate
 * to every connected client.
 */
private _origin = [0, 0, 0];
private _players = allPlayers;
if (count _players > 0) then {
    _origin = getPosATL (selectRandom _players);
};

private _created = 0;
for "_i" from 1 to 12 do {
    private _pos = _origin vectorAdd [(random 24) - 12, (random 24) - 12, 0];
    private _rabbit = createAgent ["Rabbit_F", _pos, [], 0, "CAN_COLLIDE"];
    if (!isNull _rabbit) then {
        _rabbit setDir (random 360);
        _created = _created + 1;
    };
};

diag_log format ["SCALPEL_INJECT rabbits=%1 origin=%2", _created, _origin];
