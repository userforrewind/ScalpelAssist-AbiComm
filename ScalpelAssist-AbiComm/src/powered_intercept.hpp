#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include "intercept.hpp"

namespace scalpel {
// Longitudinal forecast; steering and TopDown arc length are not simulated.
// Receding-horizon feedback always starts from the measured world velocity.
struct Motor {
    double thrust{},burn_time{},remaining{},air_friction{},scale=1;
    int phase=2;
    double ignition_remaining{};
};
inline bool valid_motor(const Motor& m) {
    return std::isfinite(m.thrust)&&std::isfinite(m.burn_time)&&std::isfinite(m.remaining)&&
        std::isfinite(m.air_friction)&&std::isfinite(m.scale)&&m.thrust>=0&&m.thrust<=10000&&
        m.burn_time>=0&&m.burn_time<=120&&m.remaining>=-1&&m.remaining<=m.burn_time+0.01&&
        m.air_friction>=0&&m.air_friction<=10&&m.scale>0&&m.scale<=1000&&m.phase>=0&&m.phase<=2&&
        std::isfinite(m.ignition_remaining)&&m.ignition_remaining>=0&&m.ignition_remaining<=120;
}
inline double motor_acceleration(const Motor& m,double speed,double future_seconds,double vertical_fraction) {
    const double remaining=m.remaining-std::max(0.0,future_seconds-m.ignition_remaining);
    const double thrust=(m.phase<2 && future_seconds>=m.ignition_remaining && m.burn_time>0 && remaining>0)
        ? m.thrust*std::clamp(4*remaining/m.burn_time,0.0,1.0) : 0;
    const double drag=0.1*m.air_friction*(2*speed+0.01*speed*speed+0.00001*speed*speed*speed);
    return m.scale*(thrust-drag)-9.80659962*vertical_fraction;
}
inline std::optional<Estimate> powered_intercept(Vec3 missile_position,Vec3 missile_velocity,
    Vec3 target_position,Vec3 target_velocity,const Motor& motor,double horizon=28,
    double target_limit=200.0/3.6) {
    if(!missile_position.finite()||!missile_velocity.finite()||!target_position.finite()||
        !target_velocity.finite()||!valid_motor(motor)||!std::isfinite(horizon)||horizon<=0||horizon>120||
        !std::isfinite(target_limit)||target_limit<=0||!speed_within_limit(target_velocity.norm(),target_limit))
        return std::nullopt;
    double speed=missile_velocity.norm(),distance=0,time=0;
    if(speed>3000) return std::nullopt;
    const auto relative=target_position-missile_position;
    if(relative.norm()<1e-6) return Estimate{0,target_position,0};
    // The range forecast assumes travel toward the intercept, not permanent travel
    // along the current heading. Keeping an ascent pitch for the entire coast made
    // the model invent an endless climb and lose reachable ground targets.
    const double vertical=relative.z/relative.norm();
    constexpr double step=0.02;
    while(time<horizon) {
        const double dt=std::min(step,horizon-time);
        const double mid_speed=std::max(0.0,speed+motor_acceleration(motor,speed,time,vertical)*dt*0.5);
        const double next_speed=std::max(0.0,speed+motor_acceleration(motor,mid_speed,time+dt*0.5,vertical)*dt);
        if(!std::isfinite(next_speed)||next_speed>3000) return std::nullopt;
        const double next_distance=distance+0.5*(speed+next_speed)*dt;
        const double next_time=time+dt;
        if((relative+target_velocity*next_time).norm()<=next_distance) {
            const double acceleration=(next_speed-speed)/dt;
            double lo=0,hi=dt;
            for(int i=0;i<24;++i) {
                const double tau=(lo+hi)*0.5;
                const double path=distance+speed*tau+0.5*acceleration*tau*tau;
                if((relative+target_velocity*(time+tau)).norm()>path) lo=tau; else hi=tau;
            }
            const double tau=(lo+hi)*0.5,t=time+tau;
            const auto aim=target_position+target_velocity*t;
            const double path=distance+speed*tau+0.5*acceleration*tau*tau;
            return Estimate{t,aim,std::abs((aim-missile_position).norm()-path)};
        }
        speed=next_speed; distance=next_distance; time=next_time;
    }
    return std::nullopt;
}
}
