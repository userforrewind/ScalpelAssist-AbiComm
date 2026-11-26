#pragma once
#include "intercept.hpp"
#include <optional>

namespace scalpel {
struct BallisticProfile { double speed_mps{900.0}; double dispersion_mrad{0.0}; bool confirmed{false}; };

// Pure analytic lead used by the ordinary gun path. Unknown weapon layouts deliberately
// use the configured default and are reported by the caller.
inline std::optional<Estimate> ballistic_lead(Vec3 shooter, Vec3 target, Vec3 velocity,
                                               const BallisticProfile& p, double horizon=8.0) {
    if(!p.speed_mps || !std::isfinite(p.speed_mps) || !shooter.finite() || !target.finite() || !velocity.finite()) return std::nullopt;
    const Vec3 r=target-shooter; const double a=velocity.dot(velocity)-p.speed_mps*p.speed_mps;
    const double b=2*r.dot(velocity), c=r.dot(r); double t=-1;
    if(std::abs(a)<1e-9) { if(b<0) t=-c/b; }
    else { const double d=b*b-4*a*c; if(d>=0) { const double s=std::sqrt(d), t1=(-b-s)/(2*a), t2=(-b+s)/(2*a); if(t1>0)t=t1; if(t2>0&&(t<0||t2<t))t=t2; } }
    if(t<0 || t>horizon || !std::isfinite(t)) return std::nullopt;
    const Vec3 aim=target+velocity*t; return Estimate{t,aim,std::abs((aim-shooter).norm()-p.speed_mps*t)};
}

class BallisticFireGate {
    bool down_{false}; int key_{};
public:
    explicit BallisticFireGate(int key=0):key_(key) {}
    void tick(bool enabled,bool focused,bool physical_fire=false) { down_=enabled && focused && physical_fire; }
    void release() { down_=false; }
    bool down() const { return down_; }
};
}
