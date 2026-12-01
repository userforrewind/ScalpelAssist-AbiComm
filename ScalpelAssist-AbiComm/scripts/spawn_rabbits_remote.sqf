// Server-owned rabbit request. The server executes createAgent, so the agents
// replicate to everyone. This only works when the server's CfgRemoteExec
// allows createAgent for the calling client; otherwise the request is rejected
// and no agents are created.
private _origin = getPosATL player;
for "_i" from 1 to 10 do {
    private _position = _origin vectorAdd [(random 16) - 8, (random 16) - 8, 0];
    ["Rabbit_F", _position, [], 0, "CAN_COLLIDE"] remoteExecCall ["createAgent", 2];
};
diag_log format ["SCALPEL_INJECT remote_requested origin=%1", _origin];
