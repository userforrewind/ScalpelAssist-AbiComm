#pragma once
#include "mouse_control.hpp"
namespace scalpel {
class CameraFollow {
    inline static ULONGLONG manual_at_{};
    HHOOK hook_{};
    ULONGLONG next_{};
    static LRESULT CALLBACK mouse_hook(int code,WPARAM message,LPARAM data) {
        if(code>=0 && message==WM_MOUSEMOVE &&
           !(reinterpret_cast<MSLLHOOKSTRUCT*>(data)->flags&LLMHF_INJECTED)) manual_at_=GetTickCount64();
        return CallNextHookEx(nullptr,code,message,data);
    }
public:
    CameraFollow() {hook_=SetWindowsHookExW(WH_MOUSE_LL,mouse_hook,GetModuleHandleW(nullptr),0);}
    ~CameraFollow() {if(hook_) UnhookWindowsHookEx(hook_);}
    CameraFollow(const CameraFollow&)=delete;
    CameraFollow& operator=(const CameraFollow&)=delete;
    static std::array<LONG,2> bounded_step(Angles error) {
        if(!std::isfinite(error.norm()) || error.norm()>0.8) return {};
        const auto step=[](double a)->LONG {return std::abs(a)<0.002?0:a>0?1:-1;};
        return {step(error.yaw),-step(error.pitch)};
    }
    void tick(DWORD pid,const CameraFrame& view,Vec3 aim,bool enabled) {
        const auto now=GetTickCount64();
        if(!enabled || !hook_ || now<next_ || now-manual_at_<700 || !game_foreground(pid)) return;
        next_=now+33;
        const auto direction=aim-view.position;
        if(!aim.finite() || direction.norm()<1 || direction.dot(view.forward)<=0) return;
        const auto delta=bounded_step(angles(direction,view));
        if(delta[0] || delta[1]) move_mouse(pid,delta[0],delta[1]);
    }
};
}
