#pragma once
#include "intercept.hpp"
#include <array>

namespace scalpel {
struct PreaimSolution {
    Vec3 direction;
    double time_seconds{};
    Vec3 aim;
    double residual_metres{};
};

namespace preaim_detail {
inline Vec3 direction(double yaw,double pitch) {
    const double c=std::cos(pitch);
    return {std::sin(yaw)*c,std::cos(yaw)*c,std::sin(pitch)};
}
// Approximate atmosphere-free-density model, not an exact Arma simulation.
inline Vec3 travel(Vec3 velocity,double seconds,double friction,double gravity) {
    const int steps=static_cast<int>(std::clamp(std::ceil(seconds/0.025+
        seconds*velocity.norm()*std::abs(friction)*4),8.0,768.0));
    const double dt=seconds/steps;
    const auto acceleration=[=](Vec3 v) {return v*(friction*v.norm())+Vec3{0,0,-9.80665*gravity};};
    Vec3 position{};
    for(int i=0;i<steps;++i) {
        const Vec3 a=acceleration(velocity);
        const Vec3 v2=velocity+a*(dt*0.5), b=acceleration(v2);
        const Vec3 v3=velocity+b*(dt*0.5), c=acceleration(v3);
        const Vec3 v4=velocity+c*dt, d=acceleration(v4);
        position=position+(velocity+v2*2+v3*2+v4)*(dt/6);
        velocity=velocity+(a+b*2+c*2+d)*(dt/6);
        if(!position.finite() || !velocity.finite()) return {NAN,NAN,NAN};
    }
    return position;
}
inline bool solve3(std::array<std::array<double,4>,3>& a,std::array<double,3>& x) {
    for(int c=0;c<3;++c) {
        int pivot=c;
        for(int r=c+1;r<3;++r) if(std::abs(a[r][c])>std::abs(a[pivot][c])) pivot=r;
        if(!std::isfinite(a[pivot][c]) || std::abs(a[pivot][c])<1e-9) return false;
        std::swap(a[c],a[pivot]);
        const double divisor=a[c][c];
        for(int k=c;k<4;++k) a[c][k]/=divisor;
        for(int r=0;r<3;++r) if(r!=c) {
            const double factor=a[r][c];
            for(int k=c;k<4;++k) a[r][k]-=factor*a[c][k];
        }
    }
    for(int i=0;i<3;++i) {x[i]=a[i][3];if(!std::isfinite(x[i])) return false;}
    return true;
}
}

inline std::optional<PreaimSolution> preaim_solve(Vec3 origin,Vec3 inherited_velocity,
    Vec3 target,Vec3 target_velocity,double speed,double air_friction,
    double gravity_coefficient,double max_time=20.0,Vec3 acceleration={}) {
    if(!origin.finite() || !inherited_velocity.finite() || !target.finite() || !target_velocity.finite() ||
       !acceleration.finite() || !std::isfinite(acceleration.norm()) ||
       !std::isfinite(speed) || speed<1 || speed>10000 || !std::isfinite(air_friction) ||
       air_friction>0 || air_friction< -0.1 || !std::isfinite(gravity_coefficient) ||
       gravity_coefficient<0 || gravity_coefficient>20 || !std::isfinite(max_time) ||
       max_time<=0 || max_time>20) return std::nullopt;
    const double acceleration_norm=acceleration.norm();
    if(acceleration_norm>80) acceleration=acceleration*(80/acceleration_norm);
    // Trust measured target acceleration for at most half a second, then coast.
    const auto predict=[&](double t) {
        const double tau=std::min(t,0.5);
        return target+target_velocity*t+acceleration*(tau*(t-0.5*tau));
    };
    const Vec3 offset=target-origin, relative=target_velocity-inherited_velocity;
    if(offset.norm()<0.1) return std::nullopt;
    const double qa=relative.dot(relative)-speed*speed, qb=2*offset.dot(relative), qc=offset.dot(offset);
    double seed=-1;
    if(std::abs(qa)<1e-8) {if(qb<0) seed=-qc/qb;}
    else {
        const double discriminant=qb*qb-4*qa*qc;
        if(discriminant<0) return std::nullopt;
        const double d=std::sqrt(discriminant), a=(-qb-d)/(2*qa), b=(-qb+d)/(2*qa);
        if(a>0) seed=a;
        if(b>0 && (seed<0 || b<seed)) seed=b;
    }
    if(seed<=0 || seed>max_time) return std::nullopt;
    double time=seed;
    Vec3 delta=offset+relative*time+Vec3{0,0,0.5*9.80665*gravity_coefficient*time*time};
    double yaw=std::atan2(delta.x,delta.y), pitch=std::atan2(delta.z,std::hypot(delta.x,delta.y));
    const auto error=[&](double y,double p,double t) {
        return preaim_detail::travel(inherited_velocity+preaim_detail::direction(y,p)*speed,
            t,air_friction,gravity_coefficient)-(predict(t)-origin);
    };
    for(int iteration=0;iteration<16;++iteration) {
        const Vec3 residual=error(yaw,pitch,time);
        const double magnitude=residual.norm();
        if(!residual.finite()) return std::nullopt;
        if(magnitude<0.05) return PreaimSolution{preaim_detail::direction(yaw,pitch),time,
            predict(time),magnitude};
        constexpr double angle_step=1e-4;
        const double time_step=std::max(1e-4,time*1e-4);
        const Vec3 dy=(error(yaw+angle_step,pitch,time)-residual)*(1/angle_step);
        const Vec3 dp=(error(yaw,pitch+angle_step,time)-residual)*(1/angle_step);
        const Vec3 dt=(error(yaw,pitch,time+time_step)-residual)*(1/time_step);
        std::array<std::array<double,4>,3> matrix{{
            {dy.x,dp.x,dt.x,-residual.x},{dy.y,dp.y,dt.y,-residual.y},{dy.z,dp.z,dt.z,-residual.z}}};
        std::array<double,3> correction{};
        if(!preaim_detail::solve3(matrix,correction)) return std::nullopt;
        bool improved=false;
        for(double weight=1;weight>=1.0/128;weight*=0.5) {
            const double y=yaw+correction[0]*weight, p=pitch+correction[1]*weight,
                t=time+correction[2]*weight;
            if(t<=0 || t>max_time || std::abs(p)>=1.5707) continue;
            if(error(y,p,t).norm()<magnitude) {yaw=y;pitch=p;time=t;improved=true;break;}
        }
        if(!improved) return std::nullopt;
    }
    return std::nullopt;
}
}
