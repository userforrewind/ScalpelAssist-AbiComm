#pragma once
#include "intercept.hpp"

namespace scalpel {
struct TerminalCorrection {
    Vec3 correction{},predicted_miss{};
    double closest_seconds{};
};
// Refine an existing intercept point using the measured relative flight path.
// This does not change missile velocity or bypass native steering limits.
inline TerminalCorrection terminal_correction(Vec3 missile,Vec3 missile_velocity,
    Vec3 target,Vec3 target_velocity,double gain,double maximum,double cone_fraction,
    double full_seconds,double start_seconds) {
    TerminalCorrection out{};
    if(!missile.finite()||!missile_velocity.finite()||!target.finite()||!target_velocity.finite()||
        !std::isfinite(gain)||!std::isfinite(maximum)||!std::isfinite(cone_fraction)||
        !std::isfinite(full_seconds)||!std::isfinite(start_seconds)||gain<=0||maximum<=0||
        cone_fraction<=0||full_seconds<=0||start_seconds<=full_seconds) return out;
    const auto r=target-missile,relative_velocity=target_velocity-missile_velocity;
    const double distance=r.norm(),speed=missile_velocity.norm(),v2=relative_velocity.dot(relative_velocity);
    if(distance<1 || speed<50 || v2<2500 || r.dot(missile_velocity)<distance*speed*0.5) return out;
    const double t=-r.dot(relative_velocity)/v2;
    if(t<=0.015 || t>=start_seconds) return out;
    out.closest_seconds=t;
    out.predicted_miss=r+relative_velocity*t;
    const double fade=std::clamp((start_seconds-t)/(start_seconds-full_seconds),0.0,1.0);
    out.correction=out.predicted_miss*(gain*fade);
    const double bound=std::min(maximum,distance*cone_fraction),length=out.correction.norm();
    if(length>bound) out.correction=out.correction*(bound/length);
    return out;
}
class TerminalFilter {
    Vec3 correction_{};
    double previous_{};
    bool started_{};
public:
    void reset(){correction_={};previous_=0;started_=false;}
    Vec3 update(double now,Vec3 requested,double smoothing,double slew) {
        if(!std::isfinite(now)||!requested.finite()||!std::isfinite(smoothing)||smoothing<=0||
            !std::isfinite(slew)||slew<=0) {reset();return {};}
        if(!started_) {started_=true;previous_=now;return {};}
        const double dt=std::clamp(now-previous_,0.0,0.1);
        previous_=now;
        auto step=(requested-correction_)*(1-std::exp(-dt/smoothing));
        const double length=step.norm(),maximum=slew*dt;
        if(length>maximum && length>0) step=step*(maximum/length);
        correction_=correction_+step;
        return correction_;
    }
};
}
