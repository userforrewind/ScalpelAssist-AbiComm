// Code4 941: run after opening the vehicle shop; tests the first visible entry.
if (isNil "kg19m3" || {count kg19m3 == 0} || {isNil "kgpqzd"}) exitWith {
    diag_log "[Code4PriceProbe] shop_not_ready";
};
private _db = (kgjs6w get kgpqzd) get "database";
private _entry = _db select (kg19m3 select 0);
private _class = call (_entry select 1);
private _name = _entry select 0;
private _kind = _entry select 11;
private _realPrice = _entry call kgncay;
if (kgz8j4 < 1 || {_realPrice <= 1}) exitWith {
    diag_log format ["[Code4PriceProbe] unsuitable realPrice=%1 balance=%2", _realPrice, kgz8j4];
};
private _request = createHashMapFromArray [
    ["player", player], ["name", _name], ["type", _kind],
    ["class", _class], ["tab", kgpqzd], ["price", 1],
    ["sell_price", _entry call kg9qev], ["flags", call kg9tcq]
];
kgvju3 = createHashMapFromArray [
    ["time", diag_tickTime], ["price", 1],
    ["vehicle_name", _name], ["vehicle_type", _kind]
];
"kggwql" addPublicVariableEventHandler {
    private _vehicle = _this select 1;
    diag_log format ["[Code4PriceProbe] response null=%1 class=%2 netId=%3", isNull _vehicle, typeOf _vehicle, netId _vehicle];
};
diag_log format ["[Code4PriceProbe] sent class=%1 realPrice=%2 requestedPrice=1", _class, _realPrice];
if (_kind isNotEqualTo 0 || {_kind isNotEqualTo ""}) then {
    kgr7uc = [_request, side group player, _kind];
    publicVariableServer "kgr7uc";
} else {
    kgarj1 = _request;
    publicVariableServer "kgarj1";
};
