// Run through run_rabbit.py only when the mission permits client remoteExec of hint.
if (hasInterface && {!isNull player}) then {
    private _message = "ScalpelAssist: hint test";
    private _commands = missionConfigFile >> "CfgRemoteExec" >> "Commands";
    private _entry = _commands >> "hint";
    private _mode = getNumber (_commands >> "mode");
    private _targets = getNumber (_entry >> "allowedTargets");

    if (_mode == 1 && {isClass _entry} && {_targets in [0, 1]}) then {
        [_message] remoteExec ["hint", 0];
        diag_log "[TulipeniHint] request sent; delivery requires server acceptance";
    } else {
        diag_log format ["[TulipeniHint] request skipped: mission mode=%1 hintEntry=%2 allowedTargets=%3", _mode, isClass _entry, _targets];
    };
};
