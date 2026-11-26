#pragma once
#include <cstdint>
#include <optional>
#include "intercept.hpp"

namespace scalpel {
struct LaunchTarget {std::uint64_t address{};bool reticle{};};
inline std::optional<LaunchTarget> choose_launch_target(std::uint64_t secondary,std::uint64_t primary) {
    if(secondary) return LaunchTarget{secondary,false};
    if(primary) return LaunchTarget{primary,true};
    return std::nullopt;
}
inline bool selection_matches(LaunchTarget choice,std::uint64_t secondary,std::uint64_t primary) {
    return choice.address && (choice.reticle ? !secondary && primary==choice.address : secondary==choice.address);
}
inline bool reticle_aligned(Vec3 camera,Vec3 forward,Vec3 target,double cone_degrees) {
    if(!camera.finite()||!forward.finite()||!target.finite()||!std::isfinite(cone_degrees)||
        cone_degrees<=0||cone_degrees>45) return false;
    const auto r=target-camera;
    const double distance=r.norm(),length=forward.norm();
    return distance>1e-6 && length>0.99 && length<1.01 &&
        r.dot(forward)>=distance*length*std::cos(cone_degrees*0.017453292519943295);
}
}
