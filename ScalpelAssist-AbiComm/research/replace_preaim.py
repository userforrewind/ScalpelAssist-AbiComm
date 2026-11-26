from pathlib import Path
p=Path('src/main.cpp');s=p.read_text(encoding='utf-8-sig')
a=s.index('class TankShellRuntime {');b=s.index('\nint runtime_setting(',a)
new=r'''class TankShellRuntime {
    scalpel::KernelMemoryReader writer_;
    bool shells_=true,bullets_=false;
    int shell_accuracy_=100,bullet_accuracy_=100;
    U64 selected_{};
    Vec3 scatter_{};
    std::mt19937 random_{std::random_device{}()};
    EspClock::time_point next_{},next_log_{};
    std::string reason_;
    void status(const std::string& reason) {
        if(reason_!=reason) {reason_=reason;std::cerr<<"PREAIM_STATE "<<reason<<" projectile_writes=0\n";}
    }
public:
    explicit TankShellRuntime(DWORD pid):writer_(pid) {}
    void set_types(bool shells,bool bullets) {shells_=shells;bullets_=bullets;}
    void set_accuracy(int shells,int bullets) {shell_accuracy_=std::clamp(shells,0,100);bullet_accuracy_=std::clamp(bullets,0,100);}
    void tick(Memory& m,U64 base,U64 world,U64 carrier,U64 actor,U64 selected,
        const std::vector<OrdinaryProjectileSample>& candidates) {
        (void)candidates;
        if(!selected || !scalpel::game_foreground(m.pid())) {status("idle");return;}
        const auto now=EspClock::now();if(now<next_) return;next_=now+16ms;
        try {
            const auto weapon=weapon_lock(m,base,carrier,actor);
            if(!weapon.state || weapon.state==carrier+build_profile::pilot_weapon_state || weapon.index<0) {
                status("unsupported_station");return;
            }
            const auto turret=weapon.state-build_profile::turret_weapon_state;
            if(m.ptr(turret)!=base+build_profile::turret_vtable_rva || m.ptr(turret+448)!=actor) {
                status("unsupported_turret");return;
            }
            // Nested mount transforms have not been decoded. Accept only a root turret.
            const auto roots=m.ptr(carrier+build_profile::aircraft_turrets);
            const auto count=m.read<int>(carrier+build_profile::aircraft_turret_count);
            if(count<0 || count>64) throw SampleChanged("Invalid root turret count");
            bool root=false;
            for(int i=0;i<count;++i) if(m.ptr(roots+static_cast<U64>(i)*8)==turret) root=true;
            if(!root) {status("nested_turret_unverified");return;}
            const auto type=m.ptr(turret+build_profile::turret_type);
            const auto records=m.ptr(weapon.state+build_profile::weapons_array);
            const auto record=records+static_cast<U64>(weapon.index)*build_profile::weapon_record_size;
            const auto weapon_type=m.ptr(record+build_profile::weapon_type_in_record);
            const auto muzzle=m.ptr(record+build_profile::weapon_record_muzzle);
            const auto muzzle_type=muzzle?m.ptr(muzzle+build_profile::muzzle_type):0;
            const auto magazine=muzzle_type?m.ptr(muzzle_type+build_profile::muzzle_magazine_type):0;
            const auto ammo=magazine?m.ptr(magazine+build_profile::magazine_ammo_type):0;
            if(!ammo || m.ptr(ammo)!=base+build_profile::ammo_type_vtable_rva) {status("unknown_ammo");return;}
            const int simulation=m.read<int>(ammo+build_profile::ammo_simulation);
            if(simulation!=0 && simulation!=6) {status("native_missile_or_unsupported_ammo");return;}
            const auto carrier_rva=m.ptr(carrier)-base;
            const bool air=std::find(build_profile::air_target_vtables.begin(),build_profile::air_target_vtables.end(),carrier_rva)!=build_profile::air_target_vtables.end();
            const bool air_bullet=air && simulation==6;
            if(air_bullet?!bullets_:!shells_) {status("disabled");return;}
            double speed=m.read<float>(magazine+build_profile::magazine_init_speed);
            const double override_speed=m.read<float>(weapon_type+build_profile::weapon_init_speed);
            if(!std::isfinite(override_speed)) throw SampleChanged("Invalid initSpeed override");
            if(simulation==6) {
                // Conditional unit-trait multiplier is not decoded; do not assume it is 1.
                const auto traits=m.ptr(record+16);
                if(traits && m.read<unsigned char>(traits+313)) {status("ammo_speed_trait_unverified");return;}
                if(override_speed>0) speed=override_speed;
                else if(override_speed<0) speed*=std::abs(override_speed);
            }
            const double friction=m.read<float>(ammo+build_profile::ammo_friction);
            const double gravity=m.read<float>(ammo+build_profile::ammo_gravity);
            const auto body=entity(m,carrier),target=entity(m,selected);
            const auto target_table=m.ptr(selected),target_type=m.ptr(selected+build_profile::entity_type);
            if(scalpel::esp_entity_dead(m,base,selected) || scalpel::esp_entity_dead(m,base,carrier)) {status("dead");return;}
            const auto view=view_state(m,base);
            const auto right=vector(m,body.state+8),up=vector(m,body.state+20),forward=vector(m,body.state+32);
            for(const auto axis:{right,up,forward}) if(std::abs(axis.norm()-1)>0.02) throw SampleChanged("Invalid carrier basis");
            const auto actual=m.read<std::array<float,2>>(turret+build_profile::turret_actual_angles);
            const auto barrel=right*(-std::sin(actual[1])*std::cos(actual[0]))+
                forward*(std::cos(actual[1])*std::cos(actual[0]))+up*std::sin(actual[0]);
            // Optics position is an explicitly approximate muzzle origin. Free-look and
            // external cameras are not a confirmed source for a pre-fire launch position.
            if((view.position-body.position).norm()>15 || barrel.dot(view.forward)<0.995) {status("gunner_view_required");return;}
            Vec3 aim;
            try {aim=vehicle_aim_position(m,base,target,g_aim_module);}
            catch(const std::exception&) {
                const auto person_getter=m.ptr(target_table+4368);
                if(person_getter!=base+0xf95dc0) throw;
                aim=target.position+Vec3{0,0,1.0};
            }
            if(selected_!=selected) {
                selected_=selected;std::uniform_real_distribution<double> unit(0,1);
                const double radius=std::sqrt(unit(random_)),angle=unit(random_)*6.283185307179586;
                scatter_={radius*std::cos(angle),0,radius*std::sin(angle)};
            }
            const auto offset=scalpel::projectile_accuracy_offset(air_bullet?bullet_accuracy_:shell_accuracy_,scatter_);
            aim=aim+vector(m,target.state+8)*offset.x+vector(m,target.state+20)*offset.z;
            const auto solution=scalpel::preaim_solve(view.position,body.velocity,aim,target.velocity,speed,friction,gravity,20);
            if(!solution) {status("no_ballistic_solution");return;}
            const auto d=solution->direction;
            const double local_pitch=std::atan2(d.dot(up),std::hypot(d.dot(right),d.dot(forward)));
            double local_yaw=-std::atan2(d.dot(right),d.dot(forward));
            local_yaw+=std::round((actual[1]-local_yaw)/6.283185307179586)*6.283185307179586;
            auto pitch_limits=m.read<std::array<float,2>>(type+build_profile::turret_type_pitch_limits);
            auto yaw_limits=m.read<std::array<float,2>>(type+build_profile::turret_type_yaw_limits);
            const auto limit_mode=m.read<unsigned char>(turret+build_profile::turret_custom_limits_mode);
            if(limit_mode) {
                if(limit_mode!=1) {status("turret_limits_transition");return;}
                const auto limits=m.read<std::array<float,4>>(turret+build_profile::turret_custom_limits);
                yaw_limits={limits[0],limits[1]};pitch_limits={limits[2],limits[3]};
            }
            if(!std::isfinite(pitch_limits[0]) || !std::isfinite(pitch_limits[1]) ||
               !std::isfinite(yaw_limits[0]) || !std::isfinite(yaw_limits[1]) ||
               pitch_limits[0]>pitch_limits[1] || yaw_limits[0]>yaw_limits[1] ||
               local_pitch<pitch_limits[0] || local_pitch>pitch_limits[1] ||
               local_yaw<yaw_limits[0] || local_yaw>yaw_limits[1]) {status("outside_turret_limits");return;}
            const auto stabilized=m.read<unsigned char>(turret+build_profile::turret_stabilized);
            if(stabilized>1) throw SampleChanged("Invalid stabilization mode");
            const std::array<float,2> command=stabilized?
                std::array<float,2>{float(std::atan2(d.z,std::hypot(d.x,d.y))),float(-std::atan2(d.x,d.y))}:
                std::array<float,2>{float(local_pitch),float(local_yaw)};
            // One 8-byte transfer to the owner's native actuator, never to a projectile.
            if(EspClock::now()-now>30ms || !scalpel::game_foreground(m.pid()) ||
               m.ptr(base+build_profile::world_pointer_rva)!=world ||
               m.ptr(m.ptr(world+build_profile::local_actor_reference)+8)!=actor ||
               m.ptr(m.ptr(world+build_profile::camera_reference)+8)!=carrier ||
               m.ptr(turret)!=base+build_profile::turret_vtable_rva || m.ptr(turret+448)!=actor ||
               m.ptr(turret+80)!=type || m.ptr(carrier+build_profile::simulation_state)!=body.state ||
               m.read<int>(weapon.state+build_profile::selected_weapon_index)!=weapon.index ||
               m.ptr(weapon.state+build_profile::weapons_array)!=records || m.ptr(record+24)!=muzzle ||
               m.ptr(muzzle+72)!=muzzle_type || m.ptr(muzzle_type+104)!=magazine || m.ptr(magazine+40)!=ammo ||
               m.ptr(selected)!=target_table || m.ptr(selected+build_profile::entity_type)!=target_type ||
               m.ptr(selected+build_profile::simulation_state)!=target.state ||
               m.read<unsigned char>(turret+804)!=stabilized) throw SampleChanged("Preaim sample changed");
            writer_.write(turret+build_profile::turret_wanted_angles,command.data(),sizeof(command));
            status("tracking");
            if(now>=next_log_) {
                next_log_=now+1s;
                std::cerr<<"PREAIM_TRACK target=0x"<<std::hex<<selected<<std::dec<<" speed="<<speed
                    <<" flight_s="<<solution->time_seconds<<" pitch="<<command[0]<<" yaw="<<command[1]
                    <<" origin=optics_approximate projectile_writes=0\n";
            }
        } catch(const std::exception& e) {status(std::string("sample_error: ")+e.what());}
    }
};
'''
s=s[:a]+new+s[b:]
s=s.replace('; SHOT_SHELL_WRITER_ENABLED: own shells receive bounded velocity correction\\n','; PREAIM_ENABLED: native turret angles only, projectile_writes=0\\n')
p.write_text(s,encoding='utf-8')
