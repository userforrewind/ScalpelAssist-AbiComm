#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include <limits>

namespace scalpel {
// Entity velocity is stored as float. Permit its representation error at a double limit.
inline double speed_limit_tolerance(double limit) {
    return std::max(1.0,std::abs(limit))*std::numeric_limits<float>::epsilon()*8;
}
inline bool speed_within_limit(double speed,double limit) {
    return std::isfinite(speed) && speed>=0 && std::isfinite(limit) && limit>0 &&
        speed<=limit+speed_limit_tolerance(limit);
}
struct Vec3 {
    double x{}, y{}, z{};
    Vec3 operator+(Vec3 b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec3 operator*(double s) const { return {x*s,y*s,z*s}; }
    double dot(Vec3 b) const { return x*b.x+y*b.y+z*b.z; }
    double norm() const { return std::sqrt(dot(*this)); }
    bool finite() const { return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z); }
};
struct Estimate { double time_seconds; Vec3 aim; double residual_metres; };

// Constant-current-speed interception seed, recalculated from measured state.
// This is NOT a complete Scalpel motor/drag/turning/TopDown simulation.
// World missile velocity already includes inherited launcher velocity.
inline std::optional<Estimate> intercept(Vec3 missile_position, Vec3 missile_velocity,
    Vec3 target_position, Vec3 target_velocity, double target_limit_mps=200.0/3.6,
    double horizon=30.0, double state_age_seconds=0.0) {
    if (!missile_position.finite() || !missile_velocity.finite() ||
        !target_position.finite() || !target_velocity.finite() ||
        !std::isfinite(horizon) || horizon<=0 || !std::isfinite(target_limit_mps) || target_limit_mps<=0 ||
        !std::isfinite(state_age_seconds) || state_age_seconds<0 || state_age_seconds>0.1 ||
        !speed_within_limit(target_velocity.norm(),target_limit_mps))
        return std::nullopt;
    const double speed=missile_velocity.norm();
    if (speed<1e-3) return std::nullopt;
    missile_position=missile_position+missile_velocity*state_age_seconds;
    target_position=target_position+target_velocity*state_age_seconds;
    const Vec3 r=target_position-missile_position;
    const double c=r.dot(r);
    if (c<1e-12) return Estimate{0,target_position,0};
    const double a=target_velocity.dot(target_velocity)-speed*speed;
    const double b=2*r.dot(target_velocity);
    double t=-1;
    if (std::abs(a)<1e-12*std::max(speed*speed,1.0)) {
        if (b<0) t=-c/b;
    } else {
        double d=b*b-4*a*c;
        const double tolerance=1e-14*(b*b+std::abs(4*a*c));
        if (d>=-tolerance) {
            d=std::max(d,0.0);
            const double q=-0.5*(b+std::copysign(std::sqrt(d),b));
            const double t1=q/a;
            const double t2=q!=0 ? c/q : -1;
            if (t1>0) t=t1;
            if (t2>0 && (t<0 || t2<t)) t=t2;
        }
    }
    if (!std::isfinite(t) || t<0 || t>horizon) return std::nullopt;
    const Vec3 aim=target_position+target_velocity*t;
    return Estimate{t,aim,std::abs((aim-missile_position).norm()-speed*t)};
}
}
