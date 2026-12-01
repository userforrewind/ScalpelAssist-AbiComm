if (hasInterface && {!isNull player}) then {
 private _v=createAgent ["Goat_random_F",player modelToWorld [0,8,0],[],0,"NONE"];
 diag_log format ["[TulipeniFunny] goat created=%1 type=%2 netId=%3",!isNull _v,typeOf _v,netId _v];
};
