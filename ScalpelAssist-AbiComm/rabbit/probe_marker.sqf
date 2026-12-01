// SQF, Arma 3 x64 pinned build, client script VM.
[] spawn {
    waitUntil {!isNull player && {!isNull (findDisplay 46)}};
    private _n = format ["probe_%1", diag_tickTime];
    private _m = createMarker [_n, getPosATL player];
    _m setMarkerType "mil_dot";
    _m setMarkerColor "ColorGreen";
    diag_log format ["PROBE_MARKER_OK %1", _n];
};
