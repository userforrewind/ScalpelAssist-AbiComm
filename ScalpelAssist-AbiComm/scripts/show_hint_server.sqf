// Execute in the server's own mission VM. Change the text before deployment.
if (isServer) then {
    ["ScalpelAssist: hint test"] remoteExec ["hint", 0];
    diag_log "[TulipeniHint] server sent hint request to connected clients";
};
