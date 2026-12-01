if (hasInterface && {!isNull player}) then {
    private _mission = missionConfigFile >> "CfgRemoteExec" >> "Commands";
    private _game = configFile >> "CfgRemoteExec" >> "Commands";
    private _missionHint = _mission >> "hint";
    private _gameHint = _game >> "hint";
    diag_log format [
        "[TulipeniHintCheck] mission=%1 missionMode=%2 missionHint=%3 missionTargets=%4 game=%5 gameMode=%6 gameHint=%7 gameTargets=%8",
        isClass _mission,
        if (isNumber (_mission >> "mode")) then {getNumber (_mission >> "mode")} else {-1},
        isClass _missionHint,
        if (isNumber (_missionHint >> "allowedTargets")) then {getNumber (_missionHint >> "allowedTargets")} else {-1},
        isClass _game,
        if (isNumber (_game >> "mode")) then {getNumber (_game >> "mode")} else {-1},
        isClass _gameHint,
        if (isNumber (_gameHint >> "allowedTargets")) then {getNumber (_gameHint >> "allowedTargets")} else {-1}
    ];
    systemChat "Hint permission check written to RPT";
};
