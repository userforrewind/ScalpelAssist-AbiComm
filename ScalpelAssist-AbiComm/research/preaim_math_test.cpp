#include "../src/preaim_math.hpp"
#include <iostream>
#include <stdexcept>

// Independently integrate with explicit midpoint at a much finer timestep.
void check(const char* name,scalpel::Vec3 inherited,scalpel::Vec3 target,
    scalpel::Vec3 movement,double speed,double drag,double gravity,scalpel::Vec3 target_acceleration={}) {
    const scalpel::Vec3 origin{100,200,30};
    const auto solution=scalpel::preaim_solve(origin,inherited,target,movement,speed,drag,gravity,20,target_acceleration);
    if(!solution) throw std::runtime_error(name);
    auto p=origin, v=inherited+solution->direction*speed;
    const int steps=static_cast<int>(std::ceil(solution->time_seconds/0.0002));
    const double dt=solution->time_seconds/steps;
    const auto acceleration=[=](scalpel::Vec3 velocity) {
        return velocity*(drag*velocity.norm())+scalpel::Vec3{0,0,-9.80665*gravity};
    };
    for(int i=0;i<steps;++i) {
        const auto half=v+acceleration(v)*(dt*0.5);
        p=p+half*dt;v=v+acceleration(half)*dt;
    }
    if(target_acceleration.norm()>80) target_acceleration=target_acceleration*(80/target_acceleration.norm());
    const double t=solution->time_seconds;
    const auto expected=t<=0.5 ? target+movement*t+target_acceleration*(0.5*t*t) :
        target+movement*0.5+target_acceleration*0.125+(movement+target_acceleration*0.5)*(t-0.5);
    const double miss=(p-expected).norm();
    if(miss>=0.5 || std::abs(solution->direction.norm()-1)>1e-9) throw std::runtime_error(name);
    if((solution->aim-expected).norm()>1e-8) throw std::runtime_error("acceleration aim mismatch");
    std::cout<<name<<" residual="<<miss<<" time="<<solution->time_seconds<<'\n';
}
int main() {try {
    check("stationary",{},{100,1200,30},{},900,0,0);
    check("drop",{},{100,2200,30},{},300,0,1);
    check("moving",{},{400,1200,90},{30,-10,3},900,0,1);
    check("drag",{},{100,2200,30},{15,0,0},900,-0.0005,1);
    check("inherited",{120,30,10},{600,1700,300},{-20,20,0},700,-0.0002,1);
    check("accelerating",{120,30,10},{600,1700,300},{-20,20,0},700,-0.0002,1,{20,10,5});
    check("accelerating close",{},{100,400,30},{20,0,0},900,0,1,{0,20,0});
    check("acceleration bounded",{},{100,1200,30},{},900,0,1,{0,200,0});
    if(scalpel::preaim_solve({}, {}, {0,1000,0},{0,1000,0},100,0,1)) throw std::runtime_error("unreachable");
    if(scalpel::preaim_solve({}, {}, {0,1000,0},{},100,0,1,0.5)) throw std::runtime_error("horizon");
    if(scalpel::preaim_solve({}, {}, {NAN,0,0},{},100,0,1)) throw std::runtime_error("nan");
    if(scalpel::preaim_solve({}, {}, {0,1000,0},{},100,0.001,1)) throw std::runtime_error("positive drag");
    if(scalpel::preaim_solve({}, {}, {0,1000,0},{},100,0,1,20,{NAN,0,0})) throw std::runtime_error("nan acceleration");
    std::cout<<"PREAIM_MATH_OK\n";return 0;
} catch(const std::exception&e) {std::cerr<<e.what()<<'\n';return 1;}}
