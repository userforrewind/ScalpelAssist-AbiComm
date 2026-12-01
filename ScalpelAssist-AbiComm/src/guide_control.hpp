#pragma once
// Included after the process reader and observed game structures in main.cpp.
// Target writes use the AbiComm device; the process handle stays read-only.
class GuideWriter {
    scalpel::KernelMemoryReader reader_;
    const Memory* memory_{};
    explicit GuideWriter(DWORD fixture_pid):reader_(fixture_pid) {}
    void write(U64 address,const void* bytes,SIZE_T count) {
        if(!pointer(address) || !count || count>12 || count-1>0x7ffffffeffff-address)
            throw std::runtime_error("Invalid guidance write range");
        if(memory_ && !memory_->alive()) throw std::runtime_error("Game process exited before guidance write");
        reader_.write(address,bytes,static_cast<DWORD>(count));
    }
public:
    static std::unique_ptr<GuideWriter> own_process_fixture() {
        return std::unique_ptr<GuideWriter>(new GuideWriter(GetCurrentProcessId()));
    }
    explicit GuideWriter(const Memory& m):reader_(m.pid()),memory_(&m) {
        if(!m.alive()) throw std::runtime_error("Game process exited before guidance writer started");
    }
    void point(U64 missile,const std::array<float,3>& point) {
        static_assert(sizeof(float)==4 && sizeof(point)==12);
        for(float value:point) if(!std::isfinite(value)) throw std::runtime_error("Non-finite guidance point");
        write(missile+build_profile::missile_position_to_follow,point.data(),sizeof(point));
    }
    void controlled(U64 missile,unsigned char flag) {
        if(flag>1) throw std::runtime_error("Invalid script-control flag");
        write(missile+build_profile::missile_script_controlled,&flag,sizeof(flag));
    }
    void native_target(U64 missile,U64 reference) {
        if(!reference || !pointer(reference)) throw std::runtime_error("Invalid native target reference");
        write(missile+build_profile::missile_target_reference,&reference,sizeof(reference));
    }
    void guidance_phase(U64 missile,int phase) {
        if(phase<0 || phase>3) throw std::runtime_error("Invalid native guidance phase");
        write(missile+build_profile::missile_guidance_phase,&phase,sizeof(phase));
    }
};
class FirePulse {
    DWORD pid_;
    bool down_{};
    ULONGLONG release_at_{};
    void release() {
        INPUT input{}; input.type=INPUT_MOUSE; input.mi.dwFlags=MOUSEEVENTF_LEFTUP;
        if(SendInput(1,&input,sizeof(input))!=1) throw winerror("Release fire input");
        down_=false;
    }
public:
    explicit FirePulse(DWORD pid):pid_(pid){}
    ~FirePulse(){if(down_) {try{release();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';}}}
    void press() {
        if(!scalpel::game_foreground(pid_)) throw std::runtime_error("Focus Arma 3 before launch");
        if(down_ || (GetAsyncKeyState(VK_LBUTTON)&0x8000)) throw std::runtime_error("Release the fire button first");
        INPUT input{}; input.type=INPUT_MOUSE; input.mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
        if(SendInput(1,&input,sizeof(input))!=1) throw winerror("Press fire input");
        down_=true; release_at_=GetTickCount64()+60;
    }
    void tick(){if(down_ && GetTickCount64()>=release_at_) release();}
};
template<class Reader> bool fast_contains(Reader& m,U64 world,U64 object) {
    const auto collection=world+build_profile::fast_entities;
    const auto count=m.template read<int>(collection+build_profile::collection_count);
    if(count<0 || count>8192) return false;
    const auto array=m.ptr(collection+build_profile::collection_array);
    if(count && !array) return false;
    std::vector<U64> values(static_cast<std::size_t>(count));
    if(count) m.bytes(array,values.data(),static_cast<DWORD>(values.size()*sizeof(U64)));
    if(m.ptr(collection+build_profile::collection_array)!=array ||
        m.template read<int>(collection+build_profile::collection_count)!=count)
        throw SampleChanged("Fast collection changed during identity sample");
    return std::find(values.begin(),values.end(),object)!=values.end();
}
template<class Reader> U64 native_missile_target(Reader& m,U64 missile) {
    const auto reference=m.ptr(missile+build_profile::missile_target_reference);
    return reference?m.ptr(reference+build_profile::reference_object):0;
}
template<class Reader> bool point_guidance_capable(Reader& m,U64 base,U64 missile) {
    if(!missile || m.ptr(missile)!=base+build_profile::missile_vtable_rva) return false;
    const auto type=m.ptr(missile+build_profile::entity_type);
    if(!type) return false;
    const auto manual=m.template read<unsigned char>(type+build_profile::type_manual_control);
    const auto lock=m.template read<unsigned>(type+build_profile::type_missile_lock_system);
    return manual!=0 || lock!=0;
}

template<class Reader,class Writer> class BasicPointLease {
    Reader& m_;
    Writer& writer_;
    U64 base_,world_,missile_,type_,vehicle_,actor_,parent_ref_,instigator_ref_;
    std::array<float,3> original_{},last_{};
    bool active_{};
    unsigned engine_rewrites_{};
    bool direct_{};
    int original_phase_{};
    bool identity() {
        return m_.alive() && m_.ptr(base_+build_profile::world_pointer_rva)==world_ &&
            fast_contains(m_,world_,missile_) && m_.ptr(missile_)==base_+build_profile::missile_vtable_rva &&
            m_.ptr(missile_+build_profile::entity_type)==type_ &&
            m_.ptr(missile_+build_profile::projectile_parent)==parent_ref_ &&
            m_.ptr(missile_+build_profile::projectile_instigator)==instigator_ref_ &&
            m_.ptr(parent_ref_+build_profile::reference_object)==vehicle_ &&
            m_.ptr(instigator_ref_+build_profile::reference_object)==actor_;
    }
    bool owned() {
        // positionToFollow is mutable engine state, not an ownership token.
        // The native profile update itself writes it (see followpoint_mutation evidence).
        return identity() && !native_missile_target(m_,missile_) &&
            m_.template read<unsigned char>(missile_+build_profile::missile_script_controlled)==1;
    }
public:
    BasicPointLease(Reader& m,Writer& writer,U64 base,U64 world,const MissileSample& shot,bool direct=false):
        m_(m),writer_(writer),base_(base),world_(world),missile_(shot.missile.address),
        type_(m.ptr(missile_+build_profile::entity_type)),vehicle_(shot.parent),actor_(shot.instigator),
        parent_ref_(m.ptr(missile_+build_profile::projectile_parent)),
        instigator_ref_(m.ptr(missile_+build_profile::projectile_instigator)),direct_(direct) {
        if(!missile_ || !parent_ref_ || !instigator_ref_ || !identity())
            throw std::runtime_error("Missile identity not stable");
        if(!point_guidance_capable(m_,base_,missile_))
            throw std::runtime_error("Projectile lacks the native Missile point-guidance capability");
        if( m_.template read<unsigned char>(missile_+build_profile::missile_script_controlled)!=0)
            throw std::runtime_error("Missile already has an object/script guidance owner");
        original_=m_.template read<std::array<float,3>>(missile_+build_profile::missile_position_to_follow);
        for(float value:original_) if(!std::isfinite(value)) throw std::runtime_error("Invalid original missile point");
        if(direct_) {
            original_phase_=m_.template read<int>(missile_+build_profile::missile_guidance_phase);
            if(original_phase_<0 || original_phase_>3) throw std::runtime_error("Unsupported native guidance phase");
            std::cerr<<"DIRECT_AIR_PHASE original="<<original_phase_<<" requested="<<build_profile::direct_guidance_phase<<'\n';
        }
        std::cerr<<"POINT_ORIGINAL missile_va=0x"<<std::hex<<missile_<<" field_va=0x"
            <<missile_+build_profile::missile_position_to_follow<<" flag_va=0x"
            <<missile_+build_profile::missile_script_controlled<<std::dec
            <<" xyz_engine="<<original_[0]<<','<<original_[1]<<','<<original_[2]<<" flag=0\n";
    }
    ~BasicPointLease() {
        if(!active_) return;
        try {
            if(owned()) {
                writer_.point(missile_,original_);
                if(direct_ && m_.template read<int>(missile_+build_profile::missile_guidance_phase)==build_profile::direct_guidance_phase)
                    writer_.guidance_phase(missile_,original_phase_);
                writer_.controlled(missile_,0);
                std::cerr<<"GUIDANCE_RELEASED native manual control restored\n";
            } else std::cerr<<"GUIDANCE_RELEASE_SKIPPED missile gone or ownership changed\n";
        } catch(const std::exception& e) {std::cerr<<"GUIDANCE_RELEASE_FAILED "<<e.what()<<'\n';}
    }
    void update(Vec3 point) {
        if(!point.finite() || point.norm()>1e7 || !identity())
            throw std::runtime_error("Guidance identity/target check failed");
        if(active_ && m_.template read<unsigned char>(missile_+build_profile::missile_script_controlled)!=1)
            throw std::runtime_error("Guidance script-control flag was revoked");
        if(!active_ && m_.template read<unsigned char>(missile_+build_profile::missile_script_controlled)!=0)
            throw std::runtime_error("Another guidance owner appeared");
        if(active_) {
            const auto current=m_.template read<std::array<float,3>>(missile_+build_profile::missile_position_to_follow);
            if(std::memcmp(current.data(),last_.data(),sizeof(last_))!=0 && ++engine_rewrites_==1)
                std::cerr<<"POINT_ENGINE_REWRITE continuing; profile may modify follow point\n";
        }
        const std::array<float,3> desired{static_cast<float>(point.x),static_cast<float>(point.z),static_cast<float>(point.y)};
        writer_.point(missile_,desired);
        last_=desired;
        if(!active_) {writer_.controlled(missile_,1);active_=true;}
        // Keep TopDown's per-frame writer out of the point-control path for aircraft.
        if(direct_) writer_.guidance_phase(missile_,build_profile::direct_guidance_phase);
        const auto actual=m_.template read<std::array<float,3>>(missile_+build_profile::missile_position_to_follow);
        for(float value:actual) if(!std::isfinite(value)) throw std::runtime_error("Non-finite missile point readback");
        if(m_.template read<unsigned char>(missile_+build_profile::missile_script_controlled)!=1)
            throw std::runtime_error("Script-control flag readback mismatch");
    }
};
using PointLease=BasicPointLease<Memory,GuideWriter>;
struct GuideTelemetry {
    const char* phase="idle";
    U64 target{};
    Vec3 aim{};
    double time_to_go{},nearest_distance=-1;
    Vec3 correction{};
    Vec3 target_aim{};
    Vec3 collision_position{};
    unsigned pose_source{};
    double pose_delay{};
    int native_guidance_phase=-1;
};
class GuideSession {
    Memory& m_;
    U64 base_;
    GuideWriter writer_;
    FirePulse fire_;
    std::unique_ptr<PointLease> lease_;
    enum class Phase {Idle,Awaiting,Tracking,Cooldown} phase_=Phase::Idle;
    U64 world_{},vehicle_{},actor_{},target_{},target_reference_{},target_table_{},target_type_{},missile_{};
    double started_{},last_good_{},cooldown_until_{},previous_target_time_{},last_update_{};
    Vec3 previous_target_position_{};
    unsigned missed_{};
    GuideTelemetry telemetry_{};
    scalpel::TerminalFilter terminal_filter_;
    double prediction_time_{},prediction_tgo_{};
    unsigned forecast_mode_{};
    bool direct_air_{};
    unsigned position_retries_{};
    void end(double now,const char* reason) {
        std::cerr<<"GUIDE_END reason="<<reason<<" nearest_distance_m="<<telemetry_.nearest_distance<<'\n';
        lease_.reset();terminal_filter_.reset();phase_=Phase::Cooldown;cooldown_until_=now+2;missile_=0;
    }
    scalpel::Motor motor(U64 missile) {
        const auto type=m_.ptr(missile+build_profile::entity_type);
        const auto simulation_type=m_.ptr(missile+build_profile::entity_simulation_type);
        if(!type || !simulation_type) throw std::runtime_error("Missing missile type");
        const double init=m_.read<float>(type+build_profile::type_init_time);
        if(!std::isfinite(init) || init<0 || init>120) throw std::runtime_error("Invalid missile initTime");
        scalpel::Motor result{
            m_.read<float>(missile+build_profile::missile_motor_thrust),
            m_.read<float>(type+build_profile::type_thrust_time),
            m_.read<float>(missile+build_profile::missile_motor_remaining),
            m_.read<float>(type+build_profile::type_air_friction),
            build_profile::motor_acceleration_scale,
            m_.read<int>(missile+build_profile::missile_motor_phase)};
        if(result.phase==0) {
            result.ignition_remaining=m_.read<float>(missile+build_profile::missile_ignition_remaining);
            if(result.ignition_remaining>init+0.01) throw std::runtime_error("Invalid live ignition countdown");
        }
        if(!scalpel::valid_motor(result)) throw std::runtime_error("Invalid live motor parameters");
        return result;
    }
public:
    GuideSession(Memory& m,U64 base):m_(m),base_(base),writer_(m),fire_(m.pid()) {
        std::cerr<<"ASSIST_WAIT F8=one launch; Ctrl+Alt+F12=exit; select a guided missile and a sensor target or aim at a primary target\n";
    }
    const GuideTelemetry& telemetry() const {return telemetry_;}
    bool engaged() const {return phase_==Phase::Awaiting || phase_==Phase::Tracking;}
    U64 tracked_missile() const {return phase_==Phase::Tracking?missile_:0;}
    void tick_input(){fire_.tick();}
    void request(double now,U64 world,const Entity& carrier,U64 actor,U64 secondary,U64 primary,
        const View& view,const WeaponLock& weapon,const MissileSample& shot,bool esp_lock=false,bool launch=true) {
        if(phase_==Phase::Awaiting || phase_==Phase::Tracking || now<cooldown_until_) {
            std::cerr<<"LAUNCH_IGNORED busy/cooldown\n";return;
        }
        if(!scalpel::game_foreground(m_.pid())) throw std::runtime_error("Focus game before F8");
        const auto choice=scalpel::choose_launch_target(secondary,primary);
        if(!choice) throw std::runtime_error("Select a sensor target or aim directly at a vehicle before F8");
        const U64 selected=choice->address;
        if(!selected || !actor || !carrier.address || selected==carrier.address || selected==actor)
            throw std::runtime_error("Select a distinct sensor target before F8");
        const auto selected_weapon=weapon_class(m_,weapon);
        if(!weapon.state || weapon.index<0 || selected_weapon.empty())
            throw std::runtime_error("No selected weapon in the local crew station");
        if(esp_lock && weapon.target && weapon.target!=selected)
            throw std::runtime_error("Native weapon lock differs from ESP lock; clear the native lock before launch");
        if(shot.own_count) throw std::runtime_error("Wait for your current missile to finish");
        // The explicit ESP selection is authoritative. Keep native weapon/target
        // references intact; point guidance uses the separately pinned target.
        const auto physics_target=entity(m_,selected);
        const auto target=collision_entity(m_,base_,physics_target);
        const auto target_aim=vehicle_aim_position(m_,base_,target);
        if(choice->reticle && !scalpel::reticle_aligned(view.position,view.forward,target_aim,
            build_profile::reticle_launch_cone_degrees))
            throw std::runtime_error("Primary target is outside the view cone; aim at the intended vehicle before F8");
        const double range=(target.position-carrier.position).norm();
        if(!scalpel::speed_within_limit(target.velocity.norm(),build_profile::target_limit_mps) ||
            range>build_profile::max_control_range || range<25)
            throw std::runtime_error("Target outside supported speed/range");
        // Carrier names are diagnostic only: guidance depends on the selected
        // crew station and the spawned projectile, not a vehicle allowlist.
        std::string carrier_class="unknown";
        try { const auto name=entity_class(m_,carrier.address); if(!name.empty()) carrier_class=name; }
        catch(const std::exception&) { /* Missing class metadata must not block launch. */ }
        world_=world;vehicle_=carrier.address;actor_=actor;target_=selected;
        target_table_=m_.ptr(target_);target_type_=m_.ptr(target_+build_profile::entity_type);
        direct_air_=std::find(build_profile::air_target_vtables.begin(),build_profile::air_target_vtables.end(),
            target_table_-base_)!=build_profile::air_target_vtables.end();
        position_retries_=0;
        previous_target_position_=physics_target.position;previous_target_time_=now;
        terminal_filter_.reset();
        prediction_time_=now;prediction_tgo_=0;forecast_mode_=0;
        telemetry_={"awaiting",target_,target.position,0,-1};
        telemetry_.target_aim=target_aim;
        telemetry_.collision_position=target.position;telemetry_.pose_source=target.pose_source;telemetry_.pose_delay=target.pose_delay;
        const auto camera_ref=m_.ptr(world+build_profile::camera_reference);
        const auto actor_ref=m_.ptr(world+build_profile::local_actor_reference);
        const auto ui=m_.ptr(world+build_profile::ui_pointer);

        if(m_.ptr(base_+build_profile::world_pointer_rva)!=world || !camera_ref || !actor_ref || !ui ||
            m_.ptr(camera_ref+build_profile::reference_object)!=vehicle_ ||
            m_.ptr(actor_ref+build_profile::reference_object)!=actor_ ||
            (!esp_lock && !scalpel::selection_matches(*choice,candidate(m_,ui,build_profile::secondary_target_reference),
                candidate(m_,ui,build_profile::primary_target_reference))) ||
            m_.ptr(target_)!=target_table_ || m_.ptr(target_+build_profile::entity_type)!=target_type_ ||
            m_.read<int>(weapon.state+build_profile::selected_weapon_index)!=weapon.index ||
            weapon_class(m_,weapon)!=selected_weapon)
            throw std::runtime_error("Selection changed before launch; press F8 again after stabilising it");
        if(launch) fire_.press();
        phase_=Phase::Awaiting;started_=last_good_=now;
        std::cerr<<"LAUNCH_REQUEST target=0x"<<std::hex<<target_<<" vehicle=0x"<<vehicle_<<std::dec
            <<" carrier_class="<<carrier_class<<" weapon="<<selected_weapon
            <<" range_m="<<range<<" target_speed_mps="<<target.velocity.norm()
            <<" selection="<<(esp_lock?"esp_lock":choice->reticle?"reticle_primary":"sensor_secondary")
            <<" launch="<<launch
            <<" target_aim="<<target_aim.x<<','<<target_aim.y<<','<<target_aim.z
            <<" pose_source="<<target.pose_source<<" native_delay="<<target.pose_delay<<'\n';
        MessageBeep(MB_OK);
    }
    void step(double now,U64 world,U64 carrier,U64 actor,const MissileSample& shot,double sample_age,bool pinned_adoption=false) {
        if(phase_==Phase::Cooldown) {
            telemetry_.phase="cooldown";
            if(now>=cooldown_until_) {phase_=Phase::Idle;telemetry_={};}
            return;
        }
        if(phase_==Phase::Idle) return;
        try {
            if(world!=world_ || carrier!=vehicle_ || actor!=actor_)
                throw std::runtime_error("Carrier/actor/world changed");
            if(phase_==Phase::Awaiting) {
                if(now-started_>build_profile::launch_wait_seconds) {end(now,"no projectile observed after input");return;}
                if(!shot.own_count) return;
                if((shot.own_count!=1 && !pinned_adoption) || !shot.missile.address) throw std::runtime_error("Ambiguous own missile");
                const auto name=entity_class(m_,shot.missile.address);
                const auto native=native_missile_target(m_,shot.missile.address);
                if(native && native!=target_) throw std::runtime_error("Native missile target differs from pinned selection");
                if(!native && !point_guidance_capable(m_,base_,shot.missile.address))
                    throw std::runtime_error("Ammo requires native target lock; lock the target before launch (T)");
                missile_=shot.missile.address;
                phase_=Phase::Tracking;missed_=0;
                std::cerr<<"MISSILE_ATTACHED address=0x"<<std::hex<<missile_<<std::dec<<" class="<<name<<'\n';
            }
            if(shot.missile.address!=missile_) {
                if(++missed_>=3) end(now,"missile left fast collection");
                return;
            }
            missed_=0;
            if(m_.ptr(target_)!=target_table_ || m_.ptr(target_+build_profile::entity_type)!=target_type_)
                throw std::runtime_error("Target identity changed");
            const auto physics_target=entity(m_,target_);
            const auto target=collision_entity(m_,base_,physics_target);
            if(!scalpel::speed_within_limit(target.velocity.norm(),build_profile::target_limit_mps))
                throw std::runtime_error("Target speed exceeded the configured limit");
            const double dt=now-previous_target_time_;
            if(!scalpel::continuous_position(previous_target_position_,physics_target.position,physics_target.velocity,
                dt,build_profile::target_limit_mps,build_profile::target_observation_slack_seconds,
                build_profile::target_position_slack_metres)) {
                if(++position_retries_==1) std::cerr<<"TARGET_SAMPLE_RETRY displacement_m="
                    <<(physics_target.position-previous_target_position_).norm()<<" dt="<<dt<<"; holding previous command\n";
                throw SampleChanged("Target position discontinuity; waiting for a coherent sample");
            }
            if(position_retries_) {std::cerr<<"TARGET_SAMPLE_RECOVERED tracking remains active\n";position_retries_=0;}
            previous_target_position_=physics_target.position;previous_target_time_=now;
            telemetry_.collision_position=target.position;telemetry_.pose_source=target.pose_source;telemetry_.pose_delay=target.pose_delay;
            const double distance=(target.position-shot.missile.position).norm();
            if(telemetry_.nearest_distance<0 || distance<telemetry_.nearest_distance) telemetry_.nearest_distance=distance;
            const auto native=native_missile_target(m_,missile_);
            if(native) {
                if(native!=target_) throw std::runtime_error("Native missile target differs from pinned selection");
                lease_.reset();
                terminal_filter_.reset();
                telemetry_.phase="native_object";
                telemetry_.aim=vehicle_aim_position(m_,base_,target);
                telemetry_.target_aim=telemetry_.aim;
                telemetry_.time_to_go=0;
                telemetry_.correction={};
                last_good_=now;
                return;
            }
            const auto motor_state=motor(missile_);
            const auto target_aim=vehicle_aim_position(m_,base_,target);
            telemetry_.target_aim=target_aim;
            // Estimate updates from actual missile velocity; launcher velocity is not added again.
            const double latency=std::clamp(sample_age+0.008,0.0,0.05);
            const auto target_now=target_aim+target.velocity*latency;
            const auto missile_now=shot.missile.position+shot.missile.velocity*latency;
            auto estimate=scalpel::powered_intercept(missile_now,shot.missile.velocity,
                target_now,target.velocity,motor_state,build_profile::control_horizon_seconds,build_profile::target_limit_mps);
            unsigned forecast_mode=0;
            if(!estimate) {
                forecast_mode=1;
                estimate=scalpel::intercept(missile_now,shot.missile.velocity,target_now,target.velocity,
                    build_profile::target_limit_mps,build_profile::control_horizon_seconds);
            }
            if(!estimate) {
                forecast_mode=2;
                // Keep following the pinned target if an approximate forecast is
                // temporarily unavailable; this is explicitly a degraded command.
                const double t=std::clamp(prediction_tgo_-(now-prediction_time_),0.0,build_profile::control_horizon_seconds);
                estimate=scalpel::Estimate{t,target_now+target.velocity*t,0};
            } else {prediction_time_=now;prediction_tgo_=estimate->time_seconds;}
            if(forecast_mode!=forecast_mode_) {
                constexpr const char* names[]{"powered","kinematic_fallback","countdown_hold"};
                std::cerr<<"FORECAST_MODE "<<names[forecast_mode]<<" tracking remains active\n";
                forecast_mode_=forecast_mode;
            }
            if(!lease_) {
                lease_=std::make_unique<PointLease>(m_,writer_,base_,world_,shot,direct_air_);
                std::cerr<<"POINT_CONTROL_BEGIN thrust="<<motor_state.thrust<<" burn_time="<<motor_state.burn_time
                    <<" scale="<<motor_state.scale<<" friction="<<motor_state.air_friction
                    <<" terminal_gain="<<build_profile::terminal_gain<<'\n';
            }
            const auto refinement=scalpel::terminal_correction(missile_now,shot.missile.velocity,
                target_now,target.velocity,build_profile::terminal_gain,build_profile::terminal_maximum_metres,
                build_profile::terminal_cone_fraction,build_profile::terminal_full_seconds,
                build_profile::terminal_start_seconds);
            auto correction=terminal_filter_.update(now,refinement.correction,
                build_profile::terminal_smoothing_seconds,build_profile::terminal_slew_mps);
            const double bound=std::min(build_profile::terminal_maximum_metres,distance*build_profile::terminal_cone_fraction);
            if(correction.norm()>bound) correction=correction*(bound/correction.norm());
            const auto aim=estimate->aim+correction;
            lease_->update(aim);
            telemetry_.native_guidance_phase=m_.read<int>(missile_+build_profile::missile_guidance_phase);
            constexpr const char* phases[]{"point_control","point_kinematic","point_hold"};
            telemetry_.phase=phases[forecast_mode];telemetry_.aim=aim;telemetry_.correction=correction;
            telemetry_.time_to_go=estimate->time_seconds;last_good_=last_update_=now;
        } catch(const SampleChanged&) {
            // An engine state-buffer swap is retryable; keep the last command for at most 100 ms.
            data_error(now);
        } catch(const std::exception& e) {end(now,e.what());}
    }
    void data_error(double now) {
        if((phase_==Phase::Tracking || phase_==Phase::Awaiting) && now-last_good_>0.1)
            end(now,"game data unavailable for 100 ms");
    }
};

// One pending launch at a time; up to eight independently pinned flights.
class MultiGuideSession {
    Memory& memory_;
    U64 base_;
    std::vector<std::unique_ptr<GuideSession>> sessions_;
    std::vector<U64> baseline_;
    GuideTelemetry idle_{};
    FastScanner scanner_;
    std::unordered_set<U64> observed_;
    U64 observed_world_{},observed_actor_{};
    bool observed_ready_{};
public:
    MultiGuideSession(Memory& memory,U64 base):memory_(memory),base_(base) {}
    bool engaged() const {
        return std::any_of(sessions_.begin(),sessions_.end(),[](const auto& s){return s->engaged();});
    }
    U64 tracked_missile() const { return 0; }
    const GuideTelemetry& telemetry() const {return sessions_.empty()?idle_:sessions_.back()->telemetry();}
    std::optional<GuideTelemetry> turret_telemetry(U64 target) const {
        for(auto i=sessions_.rbegin();i!=sessions_.rend();++i) {
            const auto& session=**i;
            if(session.engaged() && session.telemetry().target==target && session.telemetry().aim.finite())
                return session.telemetry();
        }
        return std::nullopt;
    }
    void tick_input() {for(auto& session:sessions_) session->tick_input();}
    void data_error(double now) {for(auto& session:sessions_) session->data_error(now);}
    void request(double now,U64 world,const Entity& carrier,U64 actor,U64 secondary,U64 primary,
        const View& view,const WeaponLock& weapon,const MissileSample&,bool esp_lock=false) {
        std::erase_if(sessions_,[](const auto& s){return !s->engaged();});
        if(sessions_.size()>=build_profile::max_guided_missiles)
            throw std::runtime_error("Eight guided missiles already active");
        if(std::string_view{weapon_class(memory_,weapon)}!=build_profile::scalpel_weapon)
            throw std::runtime_error("Select the Scalpel weapon before F8");
        for(const auto& session:sessions_) if(!session->tracked_missile())
            throw std::runtime_error("Wait for the previous projectile to appear before the next launch");
        // Snapshot ALL pre-existing own projectiles, including untracked ones.
        baseline_.clear();
        for(unsigned i=0;i<8192;++i) {
            auto shot=scanner_.sample(memory_,base_,world,carrier.address,actor,0,baseline_);
            if(!shot.own_count) break;
            // Scanner intentionally refuses ambiguous unpinned selection. Collect
            // identities directly from the same validated fast collection instead.
            const auto collection=world+build_profile::fast_entities;
            const auto count=memory_.read<int>(collection+build_profile::collection_count);
            const auto array=memory_.ptr(collection+build_profile::collection_array);
            for(int j=0;j<count;++j) {
                const auto object=memory_.ptr(array+static_cast<U64>(j)*8);
                if(!object || memory_.ptr(object)!=base_+build_profile::missile_vtable_rva) continue;
                const auto parent=memory_.ptr(object+build_profile::projectile_parent);
                const auto instigator=memory_.ptr(object+build_profile::projectile_instigator);
                if(parent && instigator && memory_.ptr(parent+8)==carrier.address && memory_.ptr(instigator+8)==actor)
                    baseline_.push_back(object);
            }
            if(memory_.ptr(collection+build_profile::collection_array)!=array ||
               memory_.read<int>(collection+build_profile::collection_count)!=count)
                throw SampleChanged("Launch baseline changed; retry launch");
            break;
        }
        auto session=std::make_unique<GuideSession>(memory_,base_);
        session->request(now,world,carrier,actor,secondary,primary,view,weapon,MissileSample{},esp_lock);
        sessions_.push_back(std::move(session));
        std::cerr<<"GUIDANCE_SLOTS active="<<sessions_.size()
            <<" capacity="<<build_profile::max_guided_missiles<<'\n';
    }
    void step(double now,U64 world,U64 carrier,U64 actor,const MissileSample&,double age) {
        for(auto& session:sessions_) {
            if(!session->engaged()) continue;
            try {
                const auto pinned=session->tracked_missile();
                const auto shot=pinned?scanner_.sample(memory_,base_,world,carrier,actor,pinned):
                    scanner_.sample(memory_,base_,world,carrier,actor,0,baseline_);
                session->step(now,world,carrier,actor,shot,age);
            } catch(const std::exception&) {session->data_error(now);}
        }
    }
    // Ordinary physical launches use the same ESP selection as F8. Existing
    // in-flight missiles are baselined, and each new projectile pins one target.
    void adopt(double now,U64 world,const Entity& carrier,U64 actor,U64 target,
        const View& view,const WeaponLock& weapon,double age) {
        if(observed_world_!=world || observed_actor_!=actor) {
            observed_.clear();observed_ready_=false;observed_world_=world;observed_actor_=actor;
        }
        const auto collection=world+build_profile::fast_entities;
        const auto count=memory_.read<int>(collection+build_profile::collection_count);
        if(count<0 || count>8192) throw SampleChanged("Invalid missile adoption count");
        const auto array=memory_.ptr(collection+build_profile::collection_array);
        std::unordered_set<U64> present;
        std::vector<MissileSample> fresh;
        for(int i=0;i<count;++i) {
            const auto object=memory_.ptr(array+static_cast<U64>(i)*8);
            if(!object || memory_.ptr(object)!=base_+build_profile::missile_vtable_rva) continue;
            const auto parent=memory_.ptr(object+build_profile::projectile_parent);
            const auto instigator=memory_.ptr(object+build_profile::projectile_instigator);
            if(!parent || !instigator || memory_.ptr(parent+8)!=carrier.address || memory_.ptr(instigator+8)!=actor) continue;
            present.insert(object);
            if(observed_ready_ && !observed_.contains(object)) {
                const auto shot=scanner_.sample(memory_,base_,world,carrier.address,actor,object);
                if(shot.missile.address==object) fresh.push_back(shot);
            }
        }
        if(memory_.ptr(collection+build_profile::collection_array)!=array ||
            memory_.read<int>(collection+build_profile::collection_count)!=count) throw SampleChanged("Missile adoption catalog changed");
        observed_=std::move(present);observed_ready_=true;
        std::erase_if(sessions_,[](const auto& s){return !s->engaged();});
        if(!target || !scalpel::game_foreground(memory_.pid())) return;
        for(const auto& shot:fresh) {
            if(sessions_.size()>=build_profile::max_guided_missiles) break;
            const bool assigned=std::any_of(sessions_.begin(),sessions_.end(),[&](const auto& s){
                return !s->tracked_missile() || s->tracked_missile()==shot.missile.address;});
            if(assigned) continue;
            const auto native=native_missile_target(memory_,shot.missile.address);
            if(native && native!=target) {
                std::cerr<<"ESP_MISSILE_UNAVAILABLE native target differs; native reference retained\n";continue;
            }
            if(!native && !point_guidance_capable(memory_,base_,shot.missile.address)) continue;
            auto session=std::make_unique<GuideSession>(memory_,base_);
            session->request(now,world,carrier,actor,target,0,view,weapon,MissileSample{},true,false);
            session->step(now,world,carrier.address,actor,shot,age,true);
            if(session->engaged()) {
                std::cerr<<"ESP_MISSILE_ADOPTED projectile=0x"<<std::hex<<shot.missile.address<<" target=0x"<<target<<std::dec<<'\n';
                sessions_.push_back(std::move(session));
            }
        }
    }
};
