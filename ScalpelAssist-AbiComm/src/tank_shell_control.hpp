#pragma once
#include "intercept.hpp"
#include "build_profile.hpp"
#include <stdexcept>

namespace scalpel {
inline bool spg9_carrier_class(std::string_view name) {
    return name=="B_G_Offroad_01_AT_F" || name=="O_G_Offroad_01_AT_F" || name=="I_G_Offroad_01_AT_F";
}
inline bool futura_carrier_class(std::string_view name) { return name=="O_MBT_02_railgun_F"; }
inline bool tigris_carrier_class(std::string_view name) {
    return name=="O_APC_Tracked_02_AA_F" || name=="B_APC_Wheeled_01_cannon_F" || name=="O_APC_Wheeled_02_rcws_F" || name=="I_APC_Wheeled_03_cannon_F";
}
inline bool ordinary_projectile_enabled(std::uint64_t rva,bool spg9,bool tigris,bool futura, bool airborne,bool shells,bool bullets) {
    if(futura && rva!=build_profile::missile_vtable_rva && rva!=0) return shells;
    if(rva==build_profile::shot_shell_vtable_rva) return shells;
    if(rva==build_profile::shot_bullet_vtable_rva) return tigris?shells:(airborne && bullets);
    return rva==build_profile::missile_vtable_rva && spg9 && shells;
}
inline bool ordinary_target_supported(std::uint64_t rva,bool ground_allowed) {
    for(auto air:build_profile::air_target_vtables) if(rva==air) return true;
    if(!ground_allowed) return false;
    switch(rva) {
    case 0x1b49258: case 0x1b4dd30: case 0x1c12ad0: case 0x1c5be48:
    case 0x1bdba80: case 0x1bde4a0: case 0x1c07bd8:
    case 0x1c42dc0: case 0x1c44d18: case 0x1c47140: case 0x1c49470:
        return true;
    default:return false;
    }
}
inline bool ordinary_speed_supported(std::uint64_t rva,double speed,bool spg9) {
    const bool known=rva==build_profile::shot_shell_vtable_rva ||
        rva==build_profile::shot_bullet_vtable_rva || (spg9 && rva==build_profile::missile_vtable_rva);
    return speed>=(known?1.0:150.0) && speed<=3000.0;
}
// Accuracy controls aim-point dispersion for every projectile, not a skip rate.
inline Vec3 projectile_accuracy_offset(int accuracy,Vec3 local_sample) {
    if(!local_sample.finite() || local_sample.norm()>1.000001)
        throw std::invalid_argument("Invalid aim dispersion sample");
    return local_sample*(20.0*(1.0-std::clamp(accuracy,0,100)/100.0));
}
// Works in world coordinates. A caller must validate projectile ownership and
// native state identity immediately before committing the returned velocity.
inline std::optional<Vec3> tank_shell_velocity(Vec3 position, Vec3 velocity,
    Vec3 target_position, Vec3 target_velocity, double dt,
    double turn_rate=1.5, double horizon=20.0, Vec3 target_acceleration={}, Vec3* predicted_aim=nullptr) {
    if(!std::isfinite(dt) || dt<=0 || dt>0.1 || !std::isfinite(turn_rate) ||
       turn_rate<=0 || turn_rate>10) return std::nullopt;
    const double speed=velocity.norm();
    if(!velocity.finite() || speed<1 || speed>3000) return std::nullopt;
    if(!target_acceleration.finite()) return std::nullopt;
    const auto acceleration_length=target_acceleration.norm();
    if(acceleration_length>80) target_acceleration=target_acceleration*(80/acceleration_length);
    const auto future=[&](double t) {
        // Predict the measured manoeuvre for at most one second, then coast.
        // Long-range acceleration extrapolation otherwise invents huge leads.
        const double a=std::min(t,1.0);
        return target_position+target_velocity*t+target_acceleration*(a*(t-0.5*a));
    };
    if(!target_position.finite() || !target_velocity.finite() || !std::isfinite(horizon) || horizon<=0 || horizon>30)
        return std::nullopt;
    double lo=0,hi=0;
    for(double t=0.025;t<=horizon+0.00001;t+=0.025) {
        if((future(t)-position).norm()<=speed*t) {hi=t;break;}
        lo=t;
    }
    if(hi==0) return std::nullopt;
    for(unsigned i=0;i<24;++i) {
        const auto t=(lo+hi)*0.5;
        if((future(t)-position).norm()>speed*t) lo=t;else hi=t;
    }
    const auto aim=future((lo+hi)*0.5);
    if(predicted_aim) *predicted_aim=aim;
    auto direction=aim-position;
    const auto length=direction.norm();
    if(length<1e-6) return std::nullopt;
    direction=direction*(1/length);
    const auto forward=velocity*(1/speed);
    const auto dot=std::clamp(forward.dot(direction),-1.0,1.0);
    const auto angle=std::acos(dot);
    const auto limit=turn_rate*dt;
    if(angle<=limit) return direction*speed;
    auto tangent=direction-forward*dot;
    const auto tangent_length=tangent.norm();
    // A precisely opposite heading has no unique turning plane.
    if(tangent_length<1e-9) return std::nullopt;
    const auto result=(forward*std::cos(limit)+tangent*(std::sin(limit)/tangent_length))*speed;
    return result.finite()?std::optional<Vec3>{result}:std::nullopt;
}
}









