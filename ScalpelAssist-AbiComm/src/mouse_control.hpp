#pragma once
#include <Windows.h>
#include <array>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include "intercept.hpp"

namespace scalpel {
struct CameraFrame {
    std::uint64_t address{};
    Vec3 position{},right{},up{},forward{};
    double projection_x{},projection_y{};
};
struct Angles {
    double yaw{},pitch{};
    double norm() const {return std::hypot(yaw,pitch);}
    Angles operator+(Angles b) const {return {yaw+b.yaw,pitch+b.pitch};}
    Angles operator-(Angles b) const {return {yaw-b.yaw,pitch-b.pitch};}
    Angles operator*(double s) const {return {yaw*s,pitch*s};}
};
inline Angles angles(Vec3 direction,const CameraFrame& frame) {
    const auto x=direction.dot(frame.right), y=direction.dot(frame.up), z=direction.dot(frame.forward);
    return {std::atan2(x,z),std::atan2(y,std::hypot(x,z))};
}
inline bool game_foreground(DWORD pid) {
    DWORD foreground_pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&foreground_pid);
    return foreground_pid==pid;
}
inline void move_mouse(DWORD pid,LONG x,LONG y) {
    if(!game_foreground(pid)) throw std::runtime_error("Mouse blocked: game is not foreground");
    INPUT input{}; input.type=INPUT_MOUSE;
    input.mi.dx=x; input.mi.dy=y; input.mi.dwFlags=MOUSEEVENTF_MOVE;
    if(SendInput(1,&input,sizeof(input))!=1)
        throw std::runtime_error("SendInput failed, Win32="+std::to_string(GetLastError()));
}
class Hotkeys {
    bool f8_down_{};
    ULONGLONG last_toggle_{};
public:
    bool toggle{},stop{};
    Hotkeys() {
        if(!RegisterHotKey(nullptr,1,MOD_NOREPEAT,VK_F8)) throw std::runtime_error("Cannot register F8");
        if(!RegisterHotKey(nullptr,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F12)) {
            UnregisterHotKey(nullptr,1);
            throw std::runtime_error("Cannot register Ctrl+Alt+F12");
        }
    }
    ~Hotkeys(){UnregisterHotKey(nullptr,1);UnregisterHotKey(nullptr,2);}
    void poll() {
        const auto now=GetTickCount64();
        bool event=false;
        const bool down=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
        if(down && !f8_down_) event=true;
        f8_down_=down;
        if((GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_MENU)&0x8000) &&
            (GetAsyncKeyState(VK_F12)&0x8000)) stop=true;
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            if(message.message==WM_HOTKEY && message.wParam==1) event=true;
            if(message.message==WM_HOTKEY && message.wParam==2) stop=true;
        }
        if(event && now-last_toggle_>250) {
            toggle=true; last_toggle_=now;
            std::cerr<<"HOTKEY_F8 received\n";
        }
    }
    bool take_toggle(){const bool value=toggle;toggle=false;return value;}
};
struct MouseCalibration {
    Angles x{},y{};
    double projection_x{},projection_y{};
    double determinant() const {return x.yaw*y.pitch-y.yaw*x.pitch;}
    bool valid() const {
        return std::isfinite(x.norm())&&std::isfinite(y.norm())&&
            x.norm()>=1e-6&&y.norm()>=1e-6&&x.norm()<0.05&&y.norm()<0.05&&
            std::isfinite(determinant())&&std::abs(determinant())>1e-12;
    }
    std::array<double,2> counts(Angles a) const {
        if(!valid()) throw std::runtime_error("Invalid mouse calibration");
        const double d=determinant();
        return {(a.yaw*y.pitch-y.yaw*a.pitch)/d,(x.yaw*a.pitch-a.yaw*x.pitch)/d};
    }
};
inline std::filesystem::path calibration_path() {
    wchar_t executable[32768];
    const auto n=GetModuleFileNameW(nullptr,executable,32768);
    if(!n || n>=32768) throw std::runtime_error("Calibration path failed");
    return std::filesystem::path(executable).parent_path()/L"mouse_calibration.ini";
}
inline void save_calibration(const MouseCalibration& c) {
    if(!c.valid()) throw std::runtime_error("Calibration matrix is singular");
    const auto path=calibration_path();
    const std::array<std::pair<const wchar_t*,double>,6> fields{{
        {L"x_yaw",c.x.yaw},{L"x_pitch",c.x.pitch},{L"y_yaw",c.y.yaw},{L"y_pitch",c.y.pitch},
        {L"projection_x",c.projection_x},{L"projection_y",c.projection_y}}};
    for(const auto& [name,value]:fields) {
        std::wostringstream text; text<<std::setprecision(17)<<value;
        if(!WritePrivateProfileStringW(L"Mouse",name,text.str().c_str(),path.c_str()))
            throw std::runtime_error("Cannot save mouse calibration");
    }
    if(!WritePrivateProfileStringW(L"Mouse",L"schema",L"1",path.c_str()))
        throw std::runtime_error("Cannot save calibration schema");
}
inline MouseCalibration load_calibration() {
    const auto path=calibration_path();
    if(GetPrivateProfileIntW(L"Mouse",L"schema",0,path.c_str())!=1)
        throw std::runtime_error("Run --calibrate first");
    const auto read=[&](const wchar_t* name) {
        wchar_t value[128]{};
        if(!GetPrivateProfileStringW(L"Mouse",name,L"",value,128,path.c_str()))
            throw std::runtime_error("Incomplete mouse calibration");
        std::size_t count=0; const double number=std::stod(value,&count);
        if(count!=std::wcslen(value) || !std::isfinite(number))
            throw std::runtime_error("Invalid calibration value");
        return number;
    };
    MouseCalibration c{{read(L"x_yaw"),read(L"x_pitch")},{read(L"y_yaw"),read(L"y_pitch")},
        read(L"projection_x"),read(L"projection_y")};
    if(!c.valid()) throw std::runtime_error("Invalid calibration matrix");
    return c;
}
class Calibrator {
    DWORD pid_;
    int phase_=-1;
    double since_{};
    CameraFrame before_{};
    std::array<Angles,4> deltas_{};
public:
    explicit Calibrator(DWORD pid):pid_(pid){}
    bool active() const {return phase_>=0;}
    void cancel(const char* reason) {
        if(active()) std::cerr<<"CALIBRATION_CANCELLED "<<reason<<'\n';
        phase_=-1;
    }
    void start(double now,const CameraFrame& view,Vec3 carrier_velocity) {
        if(!game_foreground(pid_)) throw std::runtime_error("Focus game before F8");
        if(carrier_velocity.norm()>2) throw std::runtime_error("Calibration requires stationary/hovering carrier");
        phase_=0; since_=now; before_=view;
        std::cerr<<"CALIBRATION_START keep mouse still for 2 seconds\n";
        MessageBeep(MB_OK);
    }
    bool update(double now,const CameraFrame& view,Vec3 carrier_velocity) {
        if(!active()) return false;
        if(!game_foreground(pid_) || carrier_velocity.norm()>2 ||
            view.address!=before_.address || std::abs(view.projection_x/before_.projection_x-1)>0.02 ||
            std::abs(view.projection_y/before_.projection_y-1)>0.02) {
            cancel("focus, camera, zoom or carrier changed"); return false;
        }
        if(now-since_<0.4) return false;
        if(now-since_>0.65) {cancel("sample gap during calibration");return false;}
        const auto change=angles(view.forward,before_);
        if(phase_==0) {
            if(change.norm()>0.003) {cancel("camera drifts; enable stable gunner optics");return false;}
        } else {
            if(change.norm()>0.3) {cancel("excessive response or manual mouse movement");return false;}
            deltas_[static_cast<std::size_t>(phase_-1)]=change;
        }
        before_=view; since_=now;
        if(phase_==0) move_mouse(pid_,24,0);
        else if(phase_==1) move_mouse(pid_,-24,0);
        else if(phase_==2) move_mouse(pid_,0,24);
        else if(phase_==3) move_mouse(pid_,0,-24);
        else {
            phase_=-1;
            const auto x=(deltas_[0]-deltas_[1])*(1.0/48);
            const auto y=(deltas_[2]-deltas_[3])*(1.0/48);
            if((deltas_[0]+deltas_[1]).norm()>(deltas_[0]-deltas_[1]).norm()*0.4+0.001 ||
               (deltas_[2]+deltas_[3]).norm()>(deltas_[2]-deltas_[3]).norm()*0.4+0.001)
                throw std::runtime_error("Asymmetric camera response; calibration rejected");
            MouseCalibration c{x,y,view.projection_x,view.projection_y};
            save_calibration(c);
            std::cerr<<"CALIBRATION_SAVED x="<<x.yaw<<','<<x.pitch<<" y="<<y.yaw<<','<<y.pitch
                <<" projection="<<c.projection_x<<','<<c.projection_y<<'\n';
            MessageBeep(MB_ICONASTERISK);
            return true;
        }
        ++phase_;
        return false;
    }
};
}
