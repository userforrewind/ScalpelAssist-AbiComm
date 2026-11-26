#pragma once
#include "intercept.hpp"

namespace scalpel {
// State-buffer updates can be clustered. This is an observation-time allowance,
// not permission for the target to exceed the configured physical speed.
inline bool continuous_position(Vec3 previous,Vec3 current,Vec3 velocity,double dt,
    double limit,double observation_slack,double spatial_slack) {
    if(!previous.finite()||!current.finite()||!velocity.finite()||!std::isfinite(dt)||dt<0||
        !std::isfinite(observation_slack)||observation_slack<0||observation_slack>0.1||
        !std::isfinite(spatial_slack)||spatial_slack<0||!speed_within_limit(velocity.norm(),limit)) return false;
    const double allowance=limit*dt+velocity.norm()*observation_slack+spatial_slack;
    return (current-previous).norm()<=allowance;
}
inline bool session_duration_complete(double elapsed,double seconds,bool engaged) {
    return elapsed>=seconds && !engaged;
}
}
