#define NOMINMAX
#include <Windows.h>
#include <TlHelp32.h>
#include <bcrypt.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <map>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <unordered_set>
#include "build_profile.hpp"
#include "intercept.hpp"
#include "powered_intercept.hpp"
#include "terminal_aim.hpp"
#include "target_selection.hpp"
#include "ballistic_assist.hpp"
#include "tank_shell_control.hpp"
#include "preaim_math.hpp"
#include "memory_ballistic.hpp"
#include "sample_validation.hpp"
#include "mouse_control.hpp"
#include "user_memory.hpp"
#include "kernel_memory.hpp"
#include "process_access.hpp"
#include "esp_snapshot.hpp"
#include "esp_overlay.hpp"

namespace {
using U64=std::uint64_t;
using scalpel::Vec3;
std::atomic<U64> g_esp_hover{},g_esp_locked{};
std::atomic<long long> g_esp_hover_time{};
long long steady_milliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
enum class AimModule { engine, cockpit, wing, tail, center };
AimModule g_aim_module=AimModule::center;
const char* aim_module_name(AimModule p) {
    switch(p){case AimModule::engine:return "engine";case AimModule::cockpit:return "cockpit";case AimModule::wing:return "wing";case AimModule::tail:return "tail";default:return "center";}
}
std::optional<AimModule> parse_aim_module(std::wstring_view v) {
    if(v==L"engine") return AimModule::engine; if(v==L"cockpit") return AimModule::cockpit;
    if(v==L"wing") return AimModule::wing; if(v==L"tail") return AimModule::tail;
    if(v==L"center") return AimModule::center; return std::nullopt;
}
struct Handle {
    HANDLE value=INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE h):value(h){}
    ~Handle(){if(value && value!=INVALID_HANDLE_VALUE) CloseHandle(value);}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    bool valid() const {return value && value!=INVALID_HANDLE_VALUE;}
};
std::runtime_error winerror(const char* operation) {
    return std::runtime_error(std::string(operation)+": Win32="+std::to_string(GetLastError()));
}
bool pointer(U64 p) {return p>=0x10000 && p<=0x7ffffffeffff;}
std::string file_hash(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if(!f) throw std::runtime_error("Cannot open game EXE for build verification");
    BCRYPT_ALG_HANDLE algorithm{};
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)
        throw std::runtime_error("SHA256 algorithm provider failed");
    struct AlgorithmGuard {BCRYPT_ALG_HANDLE h; ~AlgorithmGuard(){BCryptCloseAlgorithmProvider(h,0);}} guard{algorithm};
    BCRYPT_HASH_HANDLE hash{};
    if(BCryptCreateHash(algorithm,&hash,nullptr,0,nullptr,0,0)<0)
        throw std::runtime_error("SHA256 creation failed");
    struct HashGuard {BCRYPT_HASH_HANDLE h; ~HashGuard(){BCryptDestroyHash(h);}} hash_guard{hash};
    std::array<unsigned char,65536> block{};
    while(f) {
        f.read(reinterpret_cast<char*>(block.data()),block.size());
        const auto count=f.gcount();
        if(count>0 && BCryptHashData(hash,block.data(),static_cast<ULONG>(count),0)<0)
            throw std::runtime_error("SHA256 update failed");
    }
    if(!f.eof()) throw std::runtime_error("EXE read failed");
    std::array<unsigned char,32> digest{};
    if(BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)<0)
        throw std::runtime_error("SHA256 finish failed");
    const char* hex="0123456789abcdef";
    std::string result;
    for(auto b:digest) {result+=hex[b>>4]; result+=hex[b&15];}
    return result;
}
DWORD find_process(const wchar_t* exe) {
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    if(!snapshot.valid()) throw winerror("Process snapshot");
    PROCESSENTRY32W p{}; p.dwSize=sizeof(p);
    DWORD found=0;
    for(BOOL ok=Process32FirstW(snapshot.value,&p);ok;ok=Process32NextW(snapshot.value,&p)) {
        if(_wcsicmp(p.szExeFile,exe)==0) {
            if(found) throw std::runtime_error("Multiple matching processes; close the extra instance");
            found=p.th32ProcessID;
        }
    }
    if(!found) throw std::runtime_error(std::string("Process not running: ")+std::filesystem::path(exe).string());
    return found;
}
DWORD find_game() { return find_process(L"arma3_x64.exe"); }
U64 module_base(DWORD pid) {
    scalpel::KernelMemoryReader reader(pid);
    return reader.image_base();
}
class Memory {
    DWORD pid_;
    scalpel::KernelMemoryReader reader_;
public:
    explicit Memory(DWORD pid):
        pid_(pid),
        reader_(pid_) {
        const auto hash=file_hash(L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Arma 3\\arma3_x64.exe");
        if(hash!=build_profile::image_sha256) throw std::runtime_error("Unsupported EXE SHA256="+hash);
        const auto base=reader_.image_base();
        std::array<char,2> signature{};
        reader_.bytes(base,signature.data(),static_cast<DWORD>(signature.size()));
        if(signature != std::array<char,2>{'M','Z'}) throw std::runtime_error("Game image header mismatch");
    }
    bool alive() const {
        Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
        if(!snapshot.valid()) return false;
        PROCESSENTRY32W entry{}; entry.dwSize=sizeof(entry);
        for(BOOL ok=Process32FirstW(snapshot.value,&entry);ok;ok=Process32NextW(snapshot.value,&entry))
            if(entry.th32ProcessID==pid_ && _wcsicmp(entry.szExeFile,L"arma3_x64.exe")==0) return true;
        return false;
    }
    DWORD pid() const {return pid_;}
    void bytes(U64 address,void* destination,DWORD size) {
        reader_.bytes(address,destination,size);
    }
    template<class T> T read(U64 address) {
        static_assert(sizeof(T)<=scalpel::KernelMemoryReader::max_read);
        T value{}; bytes(address,&value,sizeof(T)); return value;
    }
    U64 ptr(U64 address) {
        const auto value=read<U64>(address);
        if(value && !pointer(value)) throw std::runtime_error("Invalid referenced pointer");
        return value;
    }
};
struct Entity {
    U64 address{},state{}; Vec3 position{},velocity{};
    U64 state_field=build_profile::simulation_state;
    unsigned pose_source{}; // 0=simulation, 1=native interpolated cache, 2=native delay extrapolation
    double pose_delay{};
};
template<class Reader> Vec3 vector(Reader& memory,U64 at) {
    const auto xyz=memory.template read<std::array<float,3>>(at);
    // Engine [x,vertical-y,z] -> public/world [x,y,vertical-z].
    Vec3 v{xyz[0],xyz[2],xyz[1]};
    if(!v.finite()) throw std::runtime_error("Non-finite vector");
    return v;
}
template<class Reader> std::string remote_string(Reader& m,U64 string) {
    if(!string) return {};
    const auto length=m.template read<unsigned>(string+build_profile::rstring_length);
    if(length<1 || length>256) throw std::runtime_error("Invalid RString length");
    std::array<char,256> bytes{};
    m.bytes(string+build_profile::rstring_characters,bytes.data(),length);
    if(bytes[length-1]!=0) throw std::runtime_error("Unterminated RString");
    std::string result(bytes.data(),length-1);
    for(unsigned char c:result)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'))
            throw std::runtime_error("Invalid class name");
    return result;
}
template<class Reader> std::string entity_class(Reader& m,U64 object) {
    const auto type=m.ptr(object+build_profile::entity_type);
    return type?remote_string(m,m.ptr(type+build_profile::entity_type_name)):std::string{};
}
void log_type_header(Memory& m,U64 object,const char* label) {
    if(!object) return;
    const auto type=m.ptr(object+build_profile::entity_type);
    const auto name=type?m.ptr(type+build_profile::entity_type_name):0;
    if(!name) return;
    const auto raw=m.read<std::array<unsigned char,32>>(name);
    std::cerr<<"TYPE_HEADER "<<label<<" object=0x"<<std::hex<<object<<" name=0x"<<name<<" raw=";
    for(auto byte:raw) std::cerr<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(byte);
    std::cerr<<std::setfill(' ')<<std::dec<<'\n';
}
using View=scalpel::CameraFrame;
View view_state(Memory& m,U64 base) {
    const auto graphics=m.ptr(base+build_profile::graphics_pointer_rva);
    const auto camera=graphics?m.ptr(graphics+build_profile::active_camera):0;
    if(!camera) throw std::runtime_error("No active view camera");
    View result{camera,vector(m,camera+build_profile::position),vector(m,camera+build_profile::camera_right),
        vector(m,camera+build_profile::camera_up),vector(m,camera+build_profile::camera_forward),
        m.read<float>(camera+build_profile::camera_projection_x),m.read<float>(camera+build_profile::camera_projection_y)};
    for(auto axis:{result.right,result.up,result.forward})
        if(std::abs(axis.norm()-1)>0.01) throw std::runtime_error("Non-unit camera basis");
    if(std::abs(result.right.dot(result.up))>0.01 || std::abs(result.right.dot(result.forward))>0.01 ||
        std::abs(result.up.dot(result.forward))>0.01 || !std::isfinite(result.projection_x) ||
        !std::isfinite(result.projection_y) || result.projection_x<=0 || result.projection_y<=0)
        throw std::runtime_error("Invalid camera basis/projection");
    if(m.ptr(graphics+build_profile::active_camera)!=camera) throw std::runtime_error("View camera changed");
    return result;
}
struct SampleChanged : std::runtime_error {using std::runtime_error::runtime_error;};
template<class Reader> Entity entity(Reader& m,U64 address) {
    if(!address) return {};
    for(unsigned attempt=0;attempt<3;++attempt) {
        const auto state=m.ptr(address+build_profile::simulation_state);
        if(!state) throw SampleChanged("Entity has no simulation state");
        Entity e{address,state,vector(m,state+build_profile::position),vector(m,state+build_profile::velocity)};
        if(m.ptr(address+build_profile::simulation_state)!=state) continue;
        if(e.position.norm()>1e7 || e.velocity.norm()>3000)
            throw std::runtime_error("Implausible state; profile needs verification");
        return e;
    }
    throw SampleChanged("Entity state changed during three sampling attempts");
}
template<class Reader> Entity collision_entity(Reader& m,U64 base,const Entity& physics) {
    if(!physics.address) return physics;
    const auto table=m.ptr(physics.address);
    if(!table || m.ptr(table+build_profile::virtual_state_slot)!=base+build_profile::render_state_getter_rva)
        throw std::runtime_error("Unsupported interpolated target-state getter");
    if(m.template read<unsigned char>(physics.address+build_profile::render_attached))
        throw std::runtime_error("Attached target interpolation is not supported");
    for(const auto field:{build_profile::render_parent_reference,build_profile::render_secondary_parent_reference}) {
        const auto parent=m.ptr(physics.address+field);
        if(parent && m.ptr(parent+build_profile::reference_object))
            throw std::runtime_error("Parented target interpolation is not supported");
    }
    if(m.template read<unsigned>(base+build_profile::interpolation_mode_rva)>2 ||
        m.template read<int>(physics.address+build_profile::render_history_count)<=1) return physics;
    const double delay=m.template read<float>(physics.address+build_profile::interpolation_delay);
    if(!std::isfinite(delay)||delay<0||delay>0.5) throw std::runtime_error("Invalid native target interpolation delay");
    if(delay==0) return physics;
    const auto frame=m.template read<unsigned>(base+build_profile::render_frame_rva);
    const auto cached_frame=m.template read<unsigned>(physics.address+build_profile::render_state_frame);
    const auto cached=m.ptr(physics.address+build_profile::render_state);
    auto target=physics;
    if(cached && static_cast<unsigned>(frame-cached_frame)<=1) {
        target.position=vector(m,cached+build_profile::position);
        target.state=cached;target.state_field=build_profile::render_state;target.pose_source=1;
        const double speed2=physics.velocity.dot(physics.velocity);
        target.pose_delay=speed2>1 ? (physics.position-target.position).dot(physics.velocity)/speed2 : 0;
        if(m.ptr(physics.address+build_profile::render_state)!=cached ||
            m.template read<unsigned>(physics.address+build_profile::render_state_frame)!=cached_frame ||
            m.template read<unsigned>(base+build_profile::render_frame_rva)!=frame)
            throw SampleChanged("Interpolated target cache changed during sample");
    } else {
        // Native per-object delay, not a per-speed correction table. A fresh cache
        // supplies rotation on the normal path; this straight-motion fallback is tagged.
        // Native e67090/e602a0 permit signed elapsed time and elapsed >= delay.
        const double elapsed=m.template read<float>(physics.address+build_profile::render_elapsed);
        if(!std::isfinite(elapsed)) throw SampleChanged("Native render elapsed time is non-finite");
        target.pose_delay=std::max(0.0,delay-elapsed);
        if(target.pose_delay>0.5) throw SampleChanged("Native collision timing exceeds the supported history window");
        target.position=target.position-target.velocity*target.pose_delay;target.pose_source=2;
    }
    if(m.ptr(physics.address+build_profile::simulation_state)!=physics.state)
        throw SampleChanged("Target simulation state changed during collision-pose sample");
    return target;
}
template<class Reader> std::optional<std::array<float,3>> module_model_point(Reader& m,U64 shape,AimModule module) {
    if(!shape || module==AimModule::center) return std::nullopt;
    struct CachedPoint { U64 wrapper{},mesh{}; std::array<float,3> local{}; };
    static std::map<std::pair<U64,int>,CachedPoint> cache;
    const auto key=std::make_pair(shape,static_cast<int>(module));
    if(const auto found=cache.find(key);found!=cache.end()) {
        if(m.ptr(found->second.wrapper+16)==found->second.mesh) return found->second.local;
        cache.erase(found);
    }
    const auto lod_count=m.template read<unsigned char>(shape+776);
    if(lod_count>64) return std::nullopt;
    const auto matches=[&](std::string name) {
        std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        switch(module) {
        case AimModule::engine:return name=="hit_engine" || name=="hitengine";
        case AimModule::cockpit:return name=="hit_cockpit" || name=="hitcockpit" || name=="pilot";
        case AimModule::wing:return name=="hit_wing_l" || name=="hitwingl" || name=="hitlwing";
        case AimModule::tail:return name=="hit_tail" || name=="hittail";
        default:return false;
        }
    };
    for(unsigned lod=0;lod<lod_count;++lod) {
        try {
            const auto wrapper=m.ptr(shape+304+8ULL*lod);
            const auto mesh=wrapper?m.ptr(wrapper+16):0;
            if(!mesh) continue;
            const auto sections=m.ptr(mesh+504); const int count=m.template read<int>(mesh+512);
            if(!sections || count<0 || count>4096) continue;
            for(int i=0;i<count;++i) {
                const auto section=sections+176ULL*i;
                std::string name;
                try {name=remote_string(m,m.ptr(section+64));}catch(const std::exception&) {continue;}
                if(!matches(name)) continue;
                const int n=m.template read<int>(section+16);
                const auto vertex_data=m.ptr(mesh+40);
                const auto indices=m.ptr(section+24),vertices=vertex_data?m.ptr(vertex_data+16):0;
                if(n<1 || n>4096 || !indices || !vertices) continue;
                std::array<float,3> sum{};
                for(int j=0;j<n;++j) {
                    const auto index=m.template read<int>(indices+4ULL*j);
                    if(index<0 || index>1000000) throw SampleChanged("Invalid module vertex");
                    const auto v=m.template read<std::array<float,3>>(vertices+12ULL*index);
                    for(unsigned k=0;k<3;++k) {
                        if(!std::isfinite(v[k]) || std::abs(v[k])>100) throw SampleChanged("Invalid module coordinate");
                        sum[k]+=v[k]/n;
                    }
                }
                if(m.ptr(wrapper+16)!=mesh || m.ptr(mesh+504)!=sections) throw SampleChanged("Module model changed");
                if(cache.size()>256) cache.clear();
                cache[key]={wrapper,mesh,sum};
                return sum;
            }
        }catch(const SampleChanged&){throw;}catch(const std::exception&) {}
    }
    return std::nullopt;
}

template<class Reader> Vec3 vehicle_aim_position(Reader& m,U64 base,const Entity& e, AimModule module=g_aim_module) {
    if(!e.address || !e.state) throw std::runtime_error("Target has no aim-position state");
    const auto table=m.ptr(e.address);
    const auto getter=table?m.ptr(table+build_profile::aim_position_slot):0;
    if(getter!=base+build_profile::vehicle_aim_getter_rva && getter!=base+build_profile::generic_aim_getter_rva)
        throw std::runtime_error("Unsupported target aimPos getter; profile needs verification");
    const auto shape=m.ptr(e.address+build_profile::entity_simulation_type);
    Vec3 point=e.position;
    if(shape) {
        const auto selected=module_model_point(m,shape,module);
        const auto local=selected?*selected:m.template read<std::array<float,3>>(shape+build_profile::shape_aim_model);
        for(float value:local) if(!std::isfinite(value) || std::abs(value)>100)
            throw std::runtime_error("Invalid native target aiming point");
        const auto right=vector(m,e.state+build_profile::state_right);
        const auto up=vector(m,e.state+build_profile::state_up);
        const auto forward=vector(m,e.state+build_profile::state_forward);
        for(const auto axis:{right,up,forward})
            if(std::abs(axis.norm()-1)>0.05) throw SampleChanged("Target aim-position basis is inconsistent");
        if(std::abs(right.dot(up))>0.05 || std::abs(right.dot(forward))>0.05 || std::abs(up.dot(forward))>0.05)
            throw SampleChanged("Target aim-position axes are inconsistent");
        // Shape model vector stays in engine [x,vertical-y,forward-z] order.
        // The basis vectors and position have already been converted to world XYZ.
        point=point+right*local[0]+up*local[1]+forward*local[2];
    }
    if(m.ptr(e.address)!=table || m.ptr(e.address+build_profile::entity_simulation_type)!=shape ||
        m.ptr(e.address+e.state_field)!=e.state)
        throw SampleChanged("Target aim-position state changed");
    return point;
}
U64 candidate(Memory& m,U64 ui,U64 field) {
    auto p=m.ptr(ui+field);
    if(!p) return 0;
    p=m.ptr(p+build_profile::target_info);
    if(!p) return 0;
    p=m.ptr(p+build_profile::target_object_reference);
    return p ? m.ptr(p+build_profile::reference_object) : 0;
}
U64 candidate_reference(Memory& m,U64 ui,U64 field) {
    auto p=m.ptr(ui+field); if(!p) return 0; p=m.ptr(p+build_profile::target_info);
    return p?m.ptr(p+build_profile::target_object_reference):0;
}
struct WeaponLock { U64 state{},target{}; int index=-1; double fraction{}; };
std::string weapon_class(Memory& m,const WeaponLock& weapon) {
    if(!weapon.state || weapon.index<0) return {};
    const auto count=m.read<int>(weapon.state+build_profile::weapons_count);
    if(weapon.index>=count || count>4096) throw std::runtime_error("Weapon index changed");
    const auto array=m.ptr(weapon.state+build_profile::weapons_array);
    const auto type=array?m.ptr(array+static_cast<U64>(weapon.index)*build_profile::weapon_record_size+
        build_profile::weapon_type_in_record):0;
    const auto config=type?m.ptr(type+build_profile::weapon_config):0;
    return config?remote_string(m,m.ptr(config+build_profile::config_name)):std::string{};
}
U64 turret_state(Memory& m,U64 turret,U64 actor,unsigned depth,
    std::unordered_set<U64>& visited) {
    if(!turret || depth>8 || visited.size()>=128 || !visited.insert(turret).second)
        return 0;
    if(m.ptr(turret+build_profile::turret_actor)==actor)
        return turret+build_profile::turret_weapon_state;
    const auto count=m.read<int>(turret+build_profile::child_turret_count);
    if(count<0 || count>64) throw std::runtime_error("Invalid child turret count");
    if(!count) return 0;
    const auto array=m.ptr(turret+build_profile::child_turrets);
    if(!array) throw std::runtime_error("Missing child turret array");
    for(int i=0;i<count;++i) {
        const auto state=turret_state(m,m.ptr(array+static_cast<U64>(i)*8),actor,depth+1,visited);
        if(state) return state;
    }
    return 0;
}
WeaponLock weapon_lock(Memory& m,U64 base,U64 vehicle,U64 actor) {
    if(!vehicle || !actor || !m.ptr(vehicle)) return {};
    U64 state=0;
    if(m.ptr(vehicle+build_profile::pilot_actor)==actor) {
        state=vehicle+build_profile::pilot_weapon_state;
    } else {
        const auto count=m.read<int>(vehicle+build_profile::aircraft_turret_count);
        if(count<0 || count>64) throw std::runtime_error("Invalid aircraft turret count");
        const auto array=m.ptr(vehicle+build_profile::aircraft_turrets);
        if(count && !array) throw std::runtime_error("Missing aircraft turret array");
        std::unordered_set<U64> visited;
        for(int i=0;i<count && !state;++i)
            state=turret_state(m,m.ptr(array+static_cast<U64>(i)*8),actor,0,visited);
    }
    if(!state) return {};
    WeaponLock result; result.state=state;
    const auto count=m.read<int>(state+build_profile::weapons_count);
    const auto index=m.read<int>(state+build_profile::selected_weapon_index);
    if(count<0 || count>4096) throw std::runtime_error("Invalid weapons count");
    if(index<0 || index>=count) return result;
    result.index=index;
    const auto array=m.ptr(state+build_profile::weapons_array);
    if(!array) throw std::runtime_error("Missing weapons array");
    const auto type=m.ptr(array+static_cast<U64>(index)*build_profile::weapon_record_size+
        build_profile::weapon_type_in_record);
    if(!type) throw std::runtime_error("Missing weapon type");
    const auto delay=m.read<float>(type+build_profile::weapon_lock_delay);
    if(!std::isfinite(delay) || delay<0 || delay>600)
        throw std::runtime_error("Invalid weapon lock delay");
    const auto reference=m.ptr(state+build_profile::weapon_target_reference);
    const auto info=reference?m.ptr(reference+build_profile::target_info):0;
    const auto object_reference=info?m.ptr(info+build_profile::target_object_reference):0;
    result.target=object_reference?m.ptr(object_reference+build_profile::reference_object):0;
    if(result.target) {
        const auto now=m.read<int>(base+build_profile::tick_milliseconds_rva);
        const auto begin=m.read<int>(state+build_profile::lock_start_tick);
        auto delta=static_cast<std::int64_t>(now)-begin;
        delta=std::clamp(delta,static_cast<std::int64_t>(-2147483647),static_cast<std::int64_t>(2147483647));
        result.fraction=delay>0 ? std::clamp(static_cast<double>(delta)*0.001/delay,0.0,1.0) : 1.0;
    }
    if(m.read<int>(state+build_profile::selected_weapon_index)!=index ||
       m.ptr(state+build_profile::weapon_target_reference)!=reference)
        throw std::runtime_error("Weapon lock changed during sample");
    return result;
}
struct MissileSample { int fast_count{}; unsigned own_count{}; Entity missile{}; U64 parent{},instigator{}; };
class FastScanner {
    std::vector<U64> entries_;
public:
    template<class Reader> MissileSample sample(Reader& m,U64 base,U64 world,U64 vehicle,U64 actor,U64 pinned=0,std::span<const U64> excluded={}) {
        const auto collection=world+build_profile::fast_entities;
        const auto count=m.template read<int>(collection+build_profile::collection_count);
        if(count<0 || count>8192) throw std::runtime_error("Invalid fast entity count");
        MissileSample result; result.fast_count=count;
        const auto array=m.ptr(collection+build_profile::collection_array);
        if(count && !array) throw std::runtime_error("Missing fast entity array");
        entries_.resize(static_cast<std::size_t>(count));
        if(count) m.bytes(array,entries_.data(),static_cast<DWORD>(entries_.size()*sizeof(U64)));
        for(auto object:entries_) {
            if(!object || std::find(excluded.begin(),excluded.end(),object)!=excluded.end()) continue;
            if(!pointer(object)) throw std::runtime_error("Invalid fast entity pointer");
            if(m.ptr(object)!=base+build_profile::missile_vtable_rva) continue;
            const auto parent_ref=m.ptr(object+build_profile::projectile_parent);
            const auto parent=parent_ref?m.ptr(parent_ref+build_profile::reference_object):0;
            const auto instigator_ref=m.ptr(object+build_profile::projectile_instigator);
            const auto instigator=instigator_ref?m.ptr(instigator_ref+build_profile::reference_object):0;
            if(parent!=vehicle || instigator!=actor || !actor) continue;
            ++result.own_count;
            if((!pinned && result.own_count==1) || object==pinned) {
                result.missile=entity(m,object);
                result.parent=parent; result.instigator=instigator;
                if(m.ptr(object)!=base+build_profile::missile_vtable_rva ||
                    m.ptr(object+build_profile::projectile_parent)!=parent_ref ||
                    m.ptr(object+build_profile::projectile_instigator)!=instigator_ref)
                    throw std::runtime_error("Missile identity changed during sample");
            }
        }
        if((!pinned && result.own_count>1) || (pinned && result.missile.address!=pinned))
            {result.missile={}; result.parent=0; result.instigator=0;}
        if(m.ptr(collection+build_profile::collection_array)!=array ||
            m.template read<int>(collection+build_profile::collection_count)!=count)
            throw std::runtime_error("Fast collection changed during sample");
        return result;
    }
};
struct OrdinaryProjectileSample { scalpel::OrdinaryProjectileObservation observation{}; };
class OrdinaryProjectileScanner {
    std::vector<U64> entries_;
public:
    template<class Reader> std::vector<OrdinaryProjectileSample> sample(
        Reader& m,U64 base,U64 world,U64 vehicle,U64 actor) {
        std::vector<OrdinaryProjectileSample> result;
        const auto collection=world+build_profile::fast_entities;
        const auto count=m.template read<int>(collection+build_profile::collection_count);
        if(count<0 || count>8192) throw std::runtime_error("Invalid fast entity count");
        const auto array=m.ptr(collection+build_profile::collection_array);
        if(count && !array) throw std::runtime_error("Missing fast entity array");
        entries_.resize(static_cast<std::size_t>(count));
        if(count) m.bytes(array,entries_.data(),static_cast<DWORD>(entries_.size()*sizeof(U64)));
        const bool spg9=scalpel::spg9_carrier_class(entity_class(m,vehicle));
        for(auto object:entries_) {
            if(!object || !pointer(object)) continue;
            // Do not read owner fields for an unidentified projectile candidate.
            try {
                const auto table=m.ptr(object);
                if(table==base+build_profile::missile_vtable_rva && !spg9) continue;
                const auto state=m.ptr(object+build_profile::simulation_state);
                if(!state) continue;
                const auto e=entity(m,object);
                if(!scalpel::ordinary_speed_supported(table-base,e.velocity.norm(),spg9)) continue;
                result.push_back({{object,m.ptr(object),0,0,e.state,e.position,e.velocity}});
            } catch(const std::exception&) { }
        }
        if(m.ptr(collection+build_profile::collection_array)!=array ||
            m.template read<int>(collection+build_profile::collection_count)!=count)
            throw std::runtime_error("Fast collection changed during ordinary projectile sample");
        (void)vehicle; (void)actor;
        return result;
    }
};
#include "guide_control.hpp"
void print_entity(const Entity& e) {
    std::cout<<",0x"<<std::hex<<e.address<<std::dec<<','<<e.position.x<<','<<e.position.y<<','<<e.position.z
             <<','<<e.velocity.x<<','<<e.velocity.y<<','<<e.velocity.z;
}
HWND game_window(DWORD pid) {
    struct Search { DWORD pid; HWND window; } search{pid,nullptr};
    EnumWindows([](HWND window,LPARAM parameter)->BOOL {
        auto& s=*reinterpret_cast<Search*>(parameter);
        DWORD owner{}; GetWindowThreadProcessId(window,&owner);
        if(owner==s.pid && IsWindowVisible(window) && !GetWindow(window,GW_OWNER)) {
            s.window=window; return FALSE;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&search));
    return search.window;
}
using EspClock=std::chrono::steady_clock;
using namespace std::chrono_literals;
class LiveEsp {
    std::unique_ptr<scalpel::EspOverlay> overlay_;
    HWND host_{};
    U64 world_{};
    std::optional<scalpel::EspCatalogScan> scan_;
    std::vector<scalpel::EspTrackedEntity> tracked_;
    EspClock::time_point catalog_time_{}, next_scan_{}, last_presented_{};
    std::string frame_error_, catalog_error_;
    bool reported_{};
    unsigned frames_{}, projected_frames_{}, updates_{}, retries_{}, dropped_{}, catalogs_{};

    void refresh_catalog(Memory& memory,U64 base) {
        const auto now=EspClock::now();
        if(now<next_scan_) return;
        try {
            if(!scan_) scan_.emplace(world_);
            const auto deadline=now+2ms;
            do {
                if(!scan_->step(memory)) continue;
                if(scalpel::esp_world(memory,base)!=world_)
                    throw scalpel::EspTransient("ESP world changed during discovery");
                tracked_=std::move(scan_->tracked);
                catalog_time_=EspClock::now();
                next_scan_=catalog_time_+100ms;
                scan_.reset();
                catalog_error_.clear();
                ++catalogs_;
                return;
            } while(EspClock::now()<deadline);
        } catch(const std::exception& error) {
            scan_.reset();
            if(catalog_error_!=error.what()) std::cerr<<"ESP_DISCOVERY_RETRY "<<error.what()<<'\n';
            catalog_error_=error.what();
        }
    }

public:
    void tick(Memory& memory,U64 base) {
        try {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&message); DispatchMessageW(&message);
            }
            const auto window=game_window(memory.pid());
            if(window!=host_) {
                overlay_.reset();
                host_=window;
                last_presented_={};
            }
            if(!window) return;
            if(!overlay_) overlay_=std::make_unique<scalpel::EspOverlay>(window);
            if(GetForegroundWindow()!=window) {
                overlay_->hide();
                last_presented_={};
            }

            const auto world=scalpel::esp_world(memory,base);
            if(world!=world_) {
                world_=world;
                scan_.reset();
                tracked_.clear();
                next_scan_={};
                last_presented_={};
            }
            if(!world) throw std::runtime_error("World pointer unavailable");

            RECT viewport{};
            if(!GetClientRect(window,&viewport) || viewport.right<=0 || viewport.bottom<=0) {
                overlay_->hide();
                return;
            }
            const double aspect=double(viewport.bottom)/viewport.right;
            // Keep the catalog while rediscovery runs. Every entity is still
            // identity-checked and freshly sampled; a slow scan is not a despawn.
            try {
                const auto sampled_at=EspClock::now();
                const auto snapshot=scalpel::read_esp_frame(memory,base,world,tracked_,
                    [&](std::vector<scalpel::EspEntity>& entities) {
                        U64 ui{};
                        try {
                            ui=memory.ptr(world+build_profile::ui_pointer);
                            if(!ui || memory.ptr(ui)!=base+build_profile::ui_vtable_rva) return;
                        } catch(const std::exception&) { return; }
                        for(const auto field:{build_profile::primary_target_reference,build_profile::secondary_target_reference}) {
                            try {
                                const auto address=candidate(memory,ui,field);
                                if(!address || std::any_of(entities.begin(),entities.end(),
                                    [address](const auto& e){return e.address==address;})) continue;
                                const auto target=entity(memory,address);
                                if(target.address) entities.push_back({address,target.position,target.velocity});
                            } catch(const std::exception&) { /* The UI reference can vanish independently. */ }
                        }
                    }, &retries_);
                std::vector<scalpel::EspMarker> markers;
                markers.reserve(snapshot.entities.size());
                int own_side=-1;
                U64 own_actor{}, own_reference{};
                try {
                    const auto reference=memory.ptr(world+build_profile::local_actor_reference);
                    own_reference=reference;
                    own_actor=reference?memory.ptr(reference+8):0;
                    if(own_actor) {
                        const auto vtable=memory.ptr(own_actor);
                        if(vtable && memory.ptr(vtable+4368)==base+0xf95dc0)
                            own_side=memory.read<int>(own_actor+0x468);
                    }
                    if(own_side<0 || own_side>3) own_side=-1;
                } catch(const std::exception&) { own_side=-1; }
                for(const auto& entity:snapshot.entities) {
                    if(entity.address==own_actor || entity.address==own_reference || scalpel::esp_entity_dead(memory,base,entity.address)) continue;
                    const auto distance=(entity.position-snapshot.camera.position).norm();
                    if(distance<1) continue;
                    // Reference dimensions in world metres, projected with the live camera.
                    double box_height=1.8,box_ratio=0.5;
                    const auto vtable_rva=memory.ptr(entity.address)-base;
                    switch(vtable_rva) {
                    case 0x1bcdb98:case 0x1bcfb10:case 0x1b3ba10:box_height=4;box_ratio=3;break;
                    case 0x1beb380:case 0x1bed320:case 0x1bf0018:case 0x1bf3af8:box_height=4;box_ratio=2;break;
                    case 0x1c42dc0:case 0x1c44d18:case 0x1c47140:case 0x1c49470:box_height=2.5;box_ratio=1.4;break;
                    case 0x1bdba80:case 0x1bde4a0:box_height=2;box_ratio=1.1;break;
                    default:break;
                    }
                    const auto feet=scalpel::esp_project(snapshot.camera,entity.position,1,1);
                    const auto head=scalpel::esp_project(snapshot.camera,entity.position+Vec3{0,0,box_height},1,1);
                    if(!feet.in_front || !head.in_front) continue;
                    const auto top=std::min(head.y,feet.y), bottom=std::max(head.y,feet.y);
                    const auto half_width=(bottom-top)*aspect*box_ratio*0.5;
                    const auto left=feet.x-half_width, right=feet.x+half_width;
                    if(top==bottom || right<=0 || left>=1 || bottom<=0 || top>=1) continue;
                    markers.push_back({left,top,right,bottom,
                        entity.class_name.empty()?L"Entity":std::wstring(entity.class_name.begin(),entity.class_name.end()),
                        distance});
                    auto& marker=markers.back();
                    marker.entity=entity.address;
                    marker.locked=entity.address==g_esp_locked.load();
                    try {
                        const auto table=memory.ptr(entity.address);
                        const auto rva=table-base;
                        // Pinned native vtables, not classname faction guesses.
                        switch(rva) {
                        case 0x1b49258: case 0x1b4dd30: case 0x1c12ad0: case 0x1c5be48:
                            marker.kind=scalpel::EspKind::Person; break;
                        case 0x1b3ba10: case 0x1bcdb98: case 0x1bcfb10: case 0x1bdba80:
                        case 0x1bde4a0: case 0x1beb380: case 0x1bed320: case 0x1bf0018:
                        case 0x1bf3af8: case 0x1c07bd8: case 0x1c14d48: case 0x1c1c1d0:
                        case 0x1c1e130: case 0x1c20760: case 0x1c40688: case 0x1c42dc0:
                        case 0x1c44d18: case 0x1c47140: case 0x1c49470: case 0x1c55558:
                            marker.kind=scalpel::EspKind::Vehicle; break;
                        default: break;
                        }
                        switch(rva) {
                        case 0x1b3ba10: case 0x1bcdb98: case 0x1bcfb10:marker.vehicle_category=0;break;
                        case 0x1beb380: case 0x1bed320: case 0x1bf0018: case 0x1bf3af8:marker.vehicle_category=1;break;
                        case 0x1c42dc0: case 0x1c44d18: case 0x1c47140: case 0x1c49470:marker.vehicle_category=2;break;
                        case 0x1bdba80: case 0x1bde4a0:marker.vehicle_category=4;break;
                        case 0x1c07bd8:marker.vehicle_category=5;break;
                        case 0x1c1c1d0: case 0x1c1e130: case 0x1c20760:marker.vehicle_category=6;break;
                        case 0x1c40688:marker.vehicle_category=7;break;
                        case 0x1c0a1d8:case 0x1c0c118:case 0x1c0e650:case 0x1c10590:
                            marker.kind=scalpel::EspKind::Vehicle;marker.vehicle_category=8;break;
                        default:break;
                        }
                        if(marker.kind==scalpel::EspKind::Vehicle && entity.class_name.find("_APC_")!=std::string::npos)
                            marker.vehicle_category=3;
                        const auto& name=entity.class_name;
                        if(name.starts_with("GroundWeaponHolder") || name.starts_with("WeaponHolder"))
                            marker.kind=scalpel::EspKind::GroundWeapon;
                        if(marker.kind==scalpel::EspKind::Vehicle)
                            marker.teammate=scalpel::esp_vehicle_has_teammate(memory,base,entity.address,own_side);
                        if(marker.kind==scalpel::EspKind::Person) {
                            // IDA 140F95DE0 returns entity[282] as base allegiance.
                            const int side=memory.read<int>(entity.address+0x468);
                            marker.civilian=side==3;
                            marker.teammate=own_side>=0 && side==own_side;
                        }
                    } catch(const std::exception&) { /* Unknown metadata remains unclassified. */ }
                }
                for(const auto& entity:snapshot.entities) {
                    try {
                        const auto rva=memory.ptr(entity.address)-base;
                        const bool air=std::find(build_profile::air_target_vtables.begin(),build_profile::air_target_vtables.end(),rva)!=build_profile::air_target_vtables.end();
                        if(!air || entity.address==own_actor || entity.velocity.norm()<1) continue;
                        const auto point=scalpel::esp_project(snapshot.camera,entity.position+entity.velocity*0.8,1,1);
                        if(!point.in_front || point.x<=0 || point.x>=1 || point.y<=0 || point.y>=1) continue;
                        const double size=0.004; const auto distance=(entity.position-snapshot.camera.position).norm();
                        markers.push_back({point.x-size,point.y-size,point.x+size,point.y+size,L"AIM LEAD",distance,true,scalpel::EspKind::Vehicle,false,false});
                    } catch(const std::exception&) {}
                }
                const auto presented=overlay_->draw(markers);
                g_esp_hover.store(presented?overlay_->target_at_reticle(markers):0);
                g_esp_hover_time.store(steady_milliseconds());
                last_presented_=presented && !markers.empty()?sampled_at:EspClock::time_point{};
                ++frames_;
                if(!markers.empty()) ++projected_frames_;
                if(presented) ++updates_;
                if(!reported_ && catalogs_) {
                    std::cerr<<"ESP_LIVE entities="<<snapshot.entities.size()<<" projected="<<markers.size()<<'\n';
                    reported_=true;
                }
                if(!frame_error_.empty()) std::cerr<<"ESP_RECOVERED entities="<<snapshot.entities.size()<<'\n';
                frame_error_.clear();
            } catch(const scalpel::EspTransient&) {
                ++dropped_;
                // Bridge at most two presentation intervals. Never reproject with a stale camera.
                if(EspClock::now()-last_presented_>=32ms || GetForegroundWindow()!=window)
                    overlay_->draw({});
            }
            refresh_catalog(memory,base);
        } catch(const std::exception& error) {
            if(overlay_) overlay_->hide();
            last_presented_={};
            if(frame_error_!=error.what()) std::cerr<<"ESP_UNAVAILABLE "<<error.what()<<'\n';
            frame_error_=error.what();
        }
    }

    void report() const {
        std::cerr<<"ESP_COMPLETED frames="<<frames_<<" projected_frames="<<projected_frames_
            <<" overlay_updates="<<updates_<<" retries="<<retries_<<" dropped="<<dropped_
            <<" catalogs="<<catalogs_<<'\n';
    }
};
void run_esp(Memory& memory,U64 base,EspClock::time_point end,std::stop_token stop={}) {
    LiveEsp esp;
    auto next=EspClock::now();
    while(!stop.stop_requested() && memory.alive() && EspClock::now()<end) {
        esp.tick(memory,base);
        next=std::max(next+16ms,EspClock::now());
        std::this_thread::sleep_until(std::min(next,end));
    }
    esp.report();
}
int esp_preview(unsigned seconds) {
    Memory memory(find_game());
    const auto base=module_base(memory.pid());
    run_esp(memory,base,EspClock::now()+std::chrono::seconds(seconds));
    return 0;
}
class BallisticAssistRuntime {
    bool reported_{}, released_{true};
    scalpel::BallisticMemoryConfig config_{};
public:
    explicit BallisticAssistRuntime(bool cli_gate=false) {
        config_.cli_gate=cli_gate;
        config_.writer_enabled=false;
        config_.layout_confirmed=build_profile::ordinary_projectile_layout_verified;
    }
    template<class Reader> void tick(Reader& m,DWORD pid,const View& view,U64 target,
        const std::vector<OrdinaryProjectileSample>& projectiles) {
        const bool focused=scalpel::game_foreground(pid);
        const bool fire_down=(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0;
        if(!config_.cli_gate) return;
        // Passive capture continues after trigger release, while shots are in flight.
        static auto next_capture=std::chrono::steady_clock::time_point{};
        const auto capture_now=std::chrono::steady_clock::now();
        if(capture_now<next_capture) return;
        next_capture=capture_now+std::chrono::milliseconds(100);
        std::optional<Entity> observed_target;
        if(target) {try {observed_target=entity(m,target);} catch(const std::exception&) {}}
        for(const auto& candidate:projectiles) {
            const auto& p=candidate.observation;
            std::cerr<<"SHELL_OBSERVATION address=0x"<<std::hex<<p.address<<" vtable=0x"<<p.vtable<<" state=0x"<<p.state
                <<" target=0x"<<target<<std::dec<<" position="<<p.position.x<<','<<p.position.y<<','<<p.position.z
                <<" velocity="<<p.velocity.x<<','<<p.velocity.y<<','<<p.velocity.z<<" speed_mps="<<p.velocity.norm()
                <<" writes=0 owner=unconfirmed";
            if(observed_target) {
                const auto estimate=scalpel::intercept(p.position,p.velocity,observed_target->position,
                    observed_target->velocity,1000.0,20.0);
                if(estimate) std::cerr<<" intercept_s="<<estimate->time_seconds<<" aim="<<estimate->aim.x<<','<<estimate->aim.y<<','<<estimate->aim.z;
                else std::cerr<<" intercept=unreachable";
            } else std::cerr<<" intercept=no_selected_target";
            std::cerr<<'\n';
        }
        (void)view;
        return;

        if(!focused || !fire_down || !target) {
            if(!released_) std::cerr<<"BALLISTIC_MEMORY_RELEASE reason="
                <<(focused?fire_down?"target_lost":"fire_released":"focus_lost")<<" writes=0 rollback=none\n";
            released_=true;
            reported_=false;
            return;
        }
        try {
            const auto target_state=entity(m,target);
            const auto lead=scalpel::ballistic_lead(view.position,target_state.position,
                target_state.velocity,{900.0,0.0,false},8.0);
            if(!lead) return;
            if(projectiles.empty()) {
                if(!reported_) { std::cerr<<"BALLISTIC_MEMORY_DIAGNOSTIC target=0x"<<std::hex
                    <<target<<std::dec<<" reason=no_projectile layout=unconfirmed\n"; reported_=true; }
                return;
            }
            const auto& p=projectiles.front().observation;
            const auto reason=scalpel::validate_ballistic_memory_request(config_,focused,fire_down,
                target,p,0,0,lead->aim-target_state.position);
            if(!reported_) {
                std::cerr<<"BALLISTIC_MEMORY_DIAGNOSTIC projectile=0x"<<std::hex<<p.address
                    <<" vtable=0x"<<p.vtable<<std::dec<<" state=0x"<<std::hex<<p.state<<std::dec
                    <<" position="<<p.position.x<<','<<p.position.y<<','<<p.position.z
                    <<" velocity="<<p.velocity.x<<','<<p.velocity.y<<','<<p.velocity.z
                    <<" reason="<<scalpel::ballistic_memory_reject_name(reason)
                    <<" owner_fields=unconfirmed writes=0\n";
                reported_=true;
            }
            released_=false;
        } catch(const std::exception& e) {
            std::cerr<<"BALLISTIC_MEMORY_DIAGNOSTIC reason=sample_error detail="<<e.what()<<" writes=0\n";
        }
    }
};
class PreaimRuntime {
    scalpel::KernelMemoryReader writer_;
    bool shells_=true,bullets_=false,missiles_=false;
    int shell_accuracy_=100,bullet_accuracy_=100;
    U64 selected_{};
    Vec3 scatter_{};
    std::mt19937 random_{std::random_device{}()};
    EspClock::time_point next_{},next_log_{};
    EspClock::time_point previous_write_{};
    U64 motion_target_{},motion_carrier_{};
    Vec3 previous_velocity_{},filtered_acceleration_{};
    EspClock::time_point motion_time_{};
    U64 guided_motion_target_{},guided_motion_carrier_{};
    std::array<double,2> guided_filtered_{},guided_velocity_{};
    EspClock::time_point guided_motion_time_{},guided_react_at_{};
    std::string reason_;
    void status(const std::string& reason) {
        if(reason_!=reason) {reason_=reason;std::cerr<<"PREAIM_STATE "<<reason<<" projectile_writes=0\n";}
    }
public:
    explicit PreaimRuntime(DWORD pid):writer_(pid) {}
    void set_types(bool shells,bool bullets,bool missiles=false) {shells_=shells;bullets_=bullets;missiles_=missiles;}
    void set_accuracy(int shells,int bullets) {shell_accuracy_=std::clamp(shells,0,100);bullet_accuracy_=std::clamp(bullets,0,100);}
    void tick(Memory& m,U64 base,U64 world,U64 carrier,U64 actor,U64 selected,
        const std::vector<OrdinaryProjectileSample>& candidates,std::optional<GuideTelemetry> missile_guide=std::nullopt) {
        (void)candidates;
        if(!selected || !scalpel::game_foreground(m.pid())) {
            previous_write_={};guided_motion_time_={};status("idle");return;
        }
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
            int root_index=-1;
            for(int i=0;i<count;++i) if(m.ptr(roots+static_cast<U64>(i)*8)==turret) root_index=i;
            if(root_index<0) {status("nested_turret_unverified");return;}
            const auto type=m.ptr(turret+build_profile::turret_type);
            const auto records=m.ptr(weapon.state+build_profile::weapons_array);
            const auto record=records+static_cast<U64>(weapon.index)*build_profile::weapon_record_size;
            const auto weapon_type=m.ptr(record+build_profile::weapon_type_in_record);
            const auto muzzle=m.ptr(record+build_profile::weapon_record_muzzle);
            const auto muzzle_type=muzzle?m.ptr(muzzle+build_profile::muzzle_type):0;
            const auto magazine=muzzle_type?m.ptr(muzzle_type+build_profile::muzzle_magazine_type):0;
            const auto ammo=magazine?m.ptr(magazine+build_profile::magazine_ammo_type):0;
            if(!ammo) {status("unknown_ammo");return;}
            const auto ammo_table=m.ptr(ammo);
            const int simulation=m.read<int>(ammo+build_profile::ammo_simulation);
            const bool guided=missiles_ && simulation==4 && ammo_table==base+build_profile::missile_ammo_type_vtable_rva;
            if(!guided && (ammo_table!=base+build_profile::ammo_type_vtable_rva || (simulation!=0 && simulation!=6))) {
                status("unsupported_ammo");return;
            }
            const auto carrier_rva=m.ptr(carrier)-base;
            const bool air=std::find(build_profile::air_target_vtables.begin(),build_profile::air_target_vtables.end(),carrier_rva)!=build_profile::air_target_vtables.end();
            const bool air_bullet=air && simulation==6;
            if(!guided && (air_bullet?!bullets_:!shells_)) {status("disabled");return;}
            double speed=m.read<float>(magazine+build_profile::magazine_init_speed);
            const double override_speed=m.read<float>(weapon_type+build_profile::weapon_init_speed);
            if(!std::isfinite(override_speed)) throw SampleChanged("Invalid initSpeed override");
            if(simulation==6) {
                // Conditional unit-trait multiplier is not decoded; do not assume it is 1.
                const auto traits=m.ptr(record+16);
                if(override_speed!=0 && traits && m.read<unsigned char>(traits+313)) {status("ammo_speed_trait_unverified");return;}
                if(override_speed>0) speed=override_speed;
                else if(override_speed<0) speed*=std::abs(override_speed);
            }
            const double friction=m.read<float>(ammo+build_profile::ammo_friction);
            const double gravity=m.read<float>(ammo+build_profile::ammo_gravity);
            const auto body=entity(m,carrier),physics_target=entity(m,selected);
            const auto target=collision_entity(m,base,physics_target);
            const auto target_table=m.ptr(selected),target_type=m.ptr(selected+build_profile::entity_type);
            if(scalpel::esp_entity_dead(m,base,selected) || scalpel::esp_entity_dead(m,base,carrier)) {status("dead");return;}
            const auto view=view_state(m,base);
            const auto right=vector(m,body.state+8),up=vector(m,body.state+20),forward=vector(m,body.state+32);
            for(const auto axis:{right,up,forward}) if(std::abs(axis.norm()-1)>0.02) throw SampleChanged("Invalid carrier basis");
            const auto state_count=m.read<int>(body.state+build_profile::turret_states_count);
            const auto state_array=m.ptr(body.state+build_profile::turret_states);
            if(state_count!=count || !state_array) throw SampleChanged("Turret state count changed");
            const auto native_state=m.ptr(state_array+static_cast<U64>(root_index)*8);
            if(!native_state || m.ptr(native_state)!=base+build_profile::turret_visual_vtable_rva)
                throw SampleChanged("Unsupported native turret state");
            const auto actual=m.read<std::array<float,2>>(native_state+build_profile::turret_physics_angles);
            if(!std::isfinite(actual[0]) || !std::isfinite(actual[1])) throw SampleChanged("Invalid actual turret angles");
            // Optics position is an explicitly approximate muzzle origin. Free-look and
            // external cameras are not a confirmed source for a pre-fire launch position.
            if((view.position-body.position).norm()>15) {status("gunner_view_required");return;}
            Vec3 aim;
            try {aim=vehicle_aim_position(m,base,target,g_aim_module);}
            catch(const std::exception&) {
                const auto person_getter=m.ptr(target_table+4368);
                if(person_getter!=base+0xf95dc0) throw;
                aim=target.position+Vec3{0,0,1.0};
            }
            std::optional<scalpel::PreaimSolution> solution;
            if(guided) {
                // Follow the existing missile calculator's final point. This is
                // only a turret consumer; it never feeds back into guidance.
                const auto point=missile_guide && missile_guide->target==selected?missile_guide->aim:aim;
                const auto delta=point-view.position;
                const auto length=delta.norm();
                if(!delta.finite() || length<0.1) {status("invalid_missile_aim");return;}
                solution=scalpel::PreaimSolution{delta*(1/length),missile_guide?missile_guide->time_to_go:0,point,0};
            } else {
            if(selected_!=selected) {
                selected_=selected;std::uniform_real_distribution<double> unit(0,1);
                const double radius=std::sqrt(unit(random_)),angle=unit(random_)*6.283185307179586;
                scatter_={radius*std::cos(angle),0,radius*std::sin(angle)};
            }
            if(motion_target_!=selected || motion_carrier_!=carrier || motion_time_==EspClock::time_point{} ||
                now-motion_time_>250ms) {
                filtered_acceleration_={};
            } else {
                const double motion_dt=std::chrono::duration<double>(now-motion_time_).count();
                if(motion_dt>0.005) {
                    auto measured=(physics_target.velocity-previous_velocity_)*(1/motion_dt);
                    const auto magnitude=measured.norm();if(magnitude>80) measured=measured*(80/magnitude);
                    const double weight=1-std::exp(-motion_dt/0.12);
                    filtered_acceleration_=filtered_acceleration_*(1-weight)+measured*weight;
                }
            }
            motion_target_=selected;motion_carrier_=carrier;motion_time_=now;previous_velocity_=physics_target.velocity;
            const auto offset=scalpel::projectile_accuracy_offset(air_bullet?bullet_accuracy_:shell_accuracy_,scatter_);
            aim=aim+vector(m,target.state+8)*offset.x+vector(m,target.state+20)*offset.z;
            const double age=std::clamp(std::chrono::duration<double>(EspClock::now()-now).count()+0.008,0.0,0.04);
            aim=aim+target.velocity*age+filtered_acceleration_*(0.5*age*age);
            solution=scalpel::preaim_solve(view.position+body.velocity*age,body.velocity,aim,
                target.velocity+filtered_acceleration_*age,speed,friction,gravity,20,filtered_acceleration_);
            }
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
            std::array<float,2> command=stabilized?
                std::array<float,2>{float(std::atan2(d.z,std::hypot(d.x,d.y))),float(-std::atan2(d.x,d.y))}:
                std::array<float,2>{float(local_pitch),float(local_yaw)};
            const double dt=previous_write_==EspClock::time_point{}?0.016:
                std::clamp(std::chrono::duration<double>(now-previous_write_).count(),0.001,0.025);
            const double pitch_rate=m.read<float>(type+80),yaw_rate=m.read<float>(type+84);
            if(!std::isfinite(pitch_rate) || !std::isfinite(yaw_rate) || pitch_rate<=0 || yaw_rate<=0 ||
                pitch_rate>20 || yaw_rate>20) throw SampleChanged("Invalid native turret rate");
            std::array<float,2> physical_command{
                float(actual[0]+std::clamp(local_pitch-actual[0],-pitch_rate*dt,pitch_rate*dt)),
                float(actual[1]+std::clamp(local_yaw-actual[1],-yaw_rate*dt,yaw_rate*dt))};
            if(guided) {
                if(guided_motion_target_!=selected || guided_motion_carrier_!=carrier ||
                    guided_motion_time_==EspClock::time_point{} || now-guided_motion_time_>150ms) {
                    guided_motion_target_=selected;guided_motion_carrier_=carrier;
                    guided_filtered_={actual[0],actual[1]};guided_velocity_={};
                    guided_react_at_=now+90ms;
                }
                guided_motion_time_=now;
                const std::array<double,2> desired{local_pitch,local_yaw},rates{pitch_rate,yaw_rate};
                const double weight=1-std::exp(-dt/0.09);
                for(unsigned axis=0;axis<2;++axis) {
                    const double delta=axis?std::remainder(desired[axis]-guided_filtered_[axis],6.283185307179586):
                        desired[axis]-guided_filtered_[axis];
                    guided_filtered_[axis]+=delta*weight;
                    const double error=axis?std::remainder(guided_filtered_[axis]-actual[axis],6.283185307179586):
                        guided_filtered_[axis]-actual[axis];
                    const double acceleration=std::min(5.0,rates[axis]*3.0);
                    const double requested=now<guided_react_at_ || std::abs(error)<0.00035?0:
                        std::copysign(std::min({rates[axis]*0.8,std::abs(error)/0.14,
                            std::sqrt(2*acceleration*std::abs(error))}),error);
                    guided_velocity_[axis]+=std::clamp(requested-guided_velocity_[axis],-acceleration*dt,acceleration*dt);
                    double step=guided_velocity_[axis]*dt;
                    if(step*error>0 && std::abs(step)>std::abs(error)) {step=error;guided_velocity_[axis]=0;}
                    physical_command[axis]=float(actual[axis]+step);
                }
                physical_command[0]=std::clamp(physical_command[0],pitch_limits[0],pitch_limits[1]);
                physical_command[1]=std::clamp(physical_command[1],yaw_limits[0],yaw_limits[1]);
                if(stabilized) {
                    const double pitch=physical_command[0],yaw=physical_command[1];
                    const auto direction=right*(-std::sin(yaw)*std::cos(pitch))+
                        forward*(std::cos(yaw)*std::cos(pitch))+up*std::sin(pitch);
                    command={float(std::atan2(direction.z,std::hypot(direction.x,direction.y))),
                        float(-std::atan2(direction.x,direction.y))};
                } else command=physical_command;
            } else guided_motion_time_={};
            // Requested and rate-limited physical turret angles; no projectile writes.
            if(EspClock::now()-now>30ms || !scalpel::game_foreground(m.pid()) ||
               m.ptr(base+build_profile::world_pointer_rva)!=world ||
               m.ptr(m.ptr(world+build_profile::local_actor_reference)+8)!=actor ||
               m.ptr(m.ptr(world+build_profile::camera_reference)+8)!=carrier ||
               m.ptr(turret)!=base+build_profile::turret_vtable_rva || m.ptr(turret+448)!=actor ||
               m.ptr(turret+80)!=type || m.ptr(carrier+build_profile::simulation_state)!=body.state ||
               m.ptr(carrier+build_profile::aircraft_turrets)!=roots ||
               m.ptr(roots+static_cast<U64>(root_index)*8)!=turret ||
               m.read<int>(body.state+build_profile::turret_states_count)!=state_count ||
               m.ptr(body.state+build_profile::turret_states)!=state_array ||
               m.ptr(state_array+static_cast<U64>(root_index)*8)!=native_state ||
               m.ptr(native_state)!=base+build_profile::turret_visual_vtable_rva ||
               m.read<int>(weapon.state+build_profile::selected_weapon_index)!=weapon.index ||
               m.ptr(weapon.state+build_profile::weapons_array)!=records || m.ptr(record+24)!=muzzle ||
               m.ptr(muzzle+72)!=muzzle_type || m.ptr(muzzle_type+104)!=magazine || m.ptr(magazine+40)!=ammo ||
               m.ptr(selected)!=target_table || m.ptr(selected+build_profile::entity_type)!=target_type ||
               m.ptr(selected+target.state_field)!=target.state ||
               m.read<unsigned char>(turret+804)!=stabilized) throw SampleChanged("Preaim sample changed");
            writer_.write(turret+build_profile::turret_wanted_angles,command.data(),sizeof(command));
            writer_.write(native_state+build_profile::turret_physics_angles,physical_command.data(),sizeof(physical_command));
            previous_write_=now;
            status("tracking");
            if(now>=next_log_) {
                next_log_=now+1s;
                std::cerr<<"PREAIM_TRACK target=0x"<<std::hex<<selected<<std::dec<<" speed="<<speed
                    <<" flight_s="<<solution->time_seconds<<" pitch="<<command[0]<<" yaw="<<command[1]
                    <<" actual_pitch="<<actual[0]<<" actual_yaw="<<actual[1]
                    <<" error_rad="<<std::hypot(local_pitch-actual[0],local_yaw-actual[1])
                    <<" target_pose="<<target.pose_source<<" target_delay="<<target.pose_delay
                    <<" acceleration="<<filtered_acceleration_.norm()
                    <<" mode="<<(guided?missile_guide?"missile_calculated_point":"missile_target_preview":"ballistic_prefire")
                    <<" origin=optics_approximate projectile_writes=0\n";
            }
        } catch(const std::exception& e) {status(std::string("sample_error: ")+e.what());}
    }
};

int runtime_setting(const wchar_t* key,int fallback) {
    static const auto path=[] {
        wchar_t executable[32768]{};
        const auto size=GetModuleFileNameW(nullptr,executable,32768);
        if(!size || size>=32768) throw std::runtime_error("Feature configuration path failed");
        return std::filesystem::path(executable).parent_path()/L"esp.ini";
    }();
    return static_cast<int>(GetPrivateProfileIntW(L"esp",key,fallback,path.c_str()));
}
bool runtime_feature(const wchar_t* key,bool fallback) {return runtime_setting(key,fallback?1:0)!=0;}
int probe(unsigned seconds,bool calibrate=false,bool assist=false,bool memory_ballistic=false,bool tank_shell=false) {
    std::cerr<<"ASSIST_REVISION "<<build_profile::assist_revision<<'\n';
    const auto pid=find_game();
    Memory memory(pid);
    const auto base=module_base(pid);
    std::unique_ptr<scalpel::Hotkeys> hotkeys;
    std::unique_ptr<MultiGuideSession> guide;
    scalpel::Calibrator calibrator(pid);
    if(calibrate || assist) {
        hotkeys=std::make_unique<scalpel::Hotkeys>();
        if(calibrate) std::cerr<<"CALIBRATION_WAIT F8=start/cancel, Ctrl+Alt+F12=exit; no firing\n";
        else guide=std::make_unique<MultiGuideSession>(memory,base);
    }
    std::cerr<<(tank_shell?"TANK_SHELL pid=":memory_ballistic?"MEMORY_BALLISTIC pid=":assist?"ASSIST pid=":calibrate?"CALIBRATION PROBE pid=":"READ-ONLY PROBE pid=")<<pid<<" base=0x"<<std::hex<<base<<std::dec
             <<(tank_shell?"; PREAIM_ENABLED: native turret angles only, projectile_writes=0\n":memory_ballistic?"; explicit gate active, ordinary writer remains profile-gated\n":assist?"; F8 launches the selected missile and enables experimental point guidance\n":calibrate?
                "; mouse pulses only after F8; no firing\n":"; candidates are NOT yet verified radar locks; NO mouse input\n");
    std::cout<<"elapsed_s,camera_entity,camera_x,camera_y,camera_z,camera_vx,camera_vy,camera_vz,"
        "primary_entity,primary_x,primary_y,primary_z,primary_vx,primary_vy,primary_vz,"
        "secondary_entity,secondary_x,secondary_y,secondary_z,secondary_vx,secondary_vy,secondary_vz,sample_ms,"
        "weapon_state,weapon_index,weapon_target,lock_fraction,fast_count,own_missiles,"
        "missile_entity,missile_x,missile_y,missile_z,missile_vx,missile_vy,missile_vz,missile_parent,missile_instigator,"
        "view_x,view_y,view_z,forward_x,forward_y,forward_z,right_x,right_y,right_z,up_x,up_y,up_z,projection_x,projection_y,"
        "guide_phase,guide_target,aim_x,aim_y,aim_z,time_to_go,nearest_distance,correction_x,correction_y,correction_z,target_aim_x,target_aim_y,target_aim_z,collision_x,collision_y,collision_z,pose_source,pose_delay,native_guidance_phase\n";
    const auto start=std::chrono::steady_clock::now();
    unsigned good=0,bad=0;
    bool metadata_logged=false;
    bool calibration_ready=false;
    bool calibration_saved=false;
    FastScanner fast_scanner;
    OrdinaryProjectileScanner ordinary_scanner;
    BallisticAssistRuntime ballistic(memory_ballistic);
    std::unique_ptr<PreaimRuntime> shell_controller;
    if(tank_shell) shell_controller=std::make_unique<PreaimRuntime>(pid);
    std::jthread esp_thread;
    if(assist) esp_thread=std::jthread([pid,base](std::stop_token stop) {
        try {
            // Each thread owns its reader and its transfer buffer.
            Memory esp_memory(pid);
            run_esp(esp_memory,base,EspClock::time_point::max(),stop);
        } catch(const std::exception& error) {
            std::cerr<<"ESP_UNAVAILABLE "<<error.what()<<'\n';
        }
    });
    U64 previous_missile=0;
    bool draining=false;
    U64 projectile_target{}, projectile_target_table{}, projectile_target_type{}, selection_world{}, selection_actor{};
    bool target_key_down=false;
    std::string weapon_lock_error;
    auto next_feature_read=EspClock::time_point{};
    bool auto_scalpel_enabled=true;
    bool manual_missiles_enabled=true;
    while(memory.alive()) {
        if(assist && EspClock::now()>=next_feature_read) {
            next_feature_read=EspClock::now()+250ms;
            const bool missiles=runtime_feature(L"missiles",true), shells=runtime_feature(L"shells",true);
            auto_scalpel_enabled=runtime_feature(L"auto_scalpel",true);
            manual_missiles_enabled=missiles;
            const bool bullets=runtime_feature(L"bullets",false);
            g_aim_module=static_cast<AimModule>(std::clamp(runtime_setting(L"aim_module",4),0,4));
            if(!missiles && !auto_scalpel_enabled && guide) {guide.reset();std::cerr<<"FEATURE guidance=0\n";}
            else if((missiles || auto_scalpel_enabled) && !guide) {
                guide=std::make_unique<MultiGuideSession>(memory,base);std::cerr<<"FEATURE guidance=1\n";
            }
            if(!shells && !bullets && !missiles && shell_controller) {shell_controller.reset();std::cerr<<"FEATURE shells=0\n";}
            else if((shells || bullets || missiles) && !shell_controller) {shell_controller=std::make_unique<PreaimRuntime>(pid);std::cerr<<"FEATURE shells=1\n";}
            if(shell_controller) {
                shell_controller->set_types(shells,bullets,missiles);
                shell_controller->set_accuracy(runtime_setting(L"shell_accuracy",100),runtime_setting(L"bullet_accuracy",100));
            }
        }
        if(guide) guide->tick_input();
        if(hotkeys) {hotkeys->poll(); if(hotkeys->stop) break;}
        const auto begin=std::chrono::steady_clock::now();
        const double elapsed=std::chrono::duration<double>(begin-start).count();
        if(seconds && scalpel::session_duration_complete(elapsed,seconds,guide && guide->engaged())) break;
        if(seconds && elapsed>=seconds && !draining) {draining=true;std::cerr<<"DURATION_END finishing the active missile before shutdown\n";}
        try {
            const auto world=memory.ptr(base+build_profile::world_pointer_rva);
            if(!world) throw std::runtime_error("No world (menu or loading)");
            const auto camera_ref=memory.ptr(world+build_profile::camera_reference);
            const auto camera_object=camera_ref?memory.ptr(camera_ref+build_profile::reference_object):0;
            if(!camera_object) throw std::runtime_error("No camera entity");
            const auto ui=memory.ptr(world+build_profile::ui_pointer);
            if(!ui || memory.ptr(ui)!=base+build_profile::ui_vtable_rva)
                throw std::runtime_error("Unrecognised InGameUI vtable");
            const auto primary=candidate(memory,ui,build_profile::primary_target_reference);
            const auto secondary=candidate(memory,ui,build_profile::secondary_target_reference);
            const auto actor_ref=memory.ptr(world+build_profile::local_actor_reference);
            const auto actor=actor_ref?memory.ptr(actor_ref+build_profile::reference_object):0;
            WeaponLock lock{};
            try {
                lock=weapon_lock(memory,base,camera_object,actor);
                weapon_lock_error.clear();
            } catch(const std::exception& error) {
                if(weapon_lock_error!=error.what()) {
                    weapon_lock_error=error.what();
                    std::cerr<<"WEAPON_LOCK_UNAVAILABLE "<<weapon_lock_error<<'\n';
                }
            }
            const auto shot=fast_scanner.sample(memory,base,world,camera_object,actor,guide?guide->tracked_missile():0);
            const auto view=view_state(memory,base);
            std::vector<OrdinaryProjectileSample> ordinary_projectiles;
            // Pre-fire aiming no longer consumes ordinary in-flight projectiles.
            // Scanning them during a burst only invalidates an otherwise fresh frame.
            if(memory_ballistic)
                ordinary_projectiles=ordinary_scanner.sample(memory,base,world,camera_object,actor);
            if(selection_world!=world || selection_actor!=actor) {
                projectile_target=0;g_esp_locked.store(0);selection_world=world;selection_actor=actor;
            }
            const bool key_down=scalpel::game_foreground(pid) && (GetAsyncKeyState('T')&0x8000)!=0;
            const bool select_edge=key_down && !target_key_down;
            target_key_down=key_down;
            const auto hovered=g_esp_hover.load();
            const auto explicit_target=select_edge && steady_milliseconds()-g_esp_hover_time.load()<100?hovered:0;
            if(select_edge && (!explicit_target || explicit_target==projectile_target)) {
                projectile_target=0;g_esp_locked.store(0);
                std::cerr<<"ESP_TARGET_UNLOCKED\n";
            } else if(explicit_target) {
                try {
                    const auto table=memory.ptr(explicit_target);
                    if(!scalpel::esp_entity_dead(memory,base,explicit_target)) {
                        if(projectile_target!=explicit_target) std::cerr<<"PROJECTILE_TARGET_PINNED address=0x"<<std::hex<<explicit_target<<std::dec<<'\n';
                        projectile_target=explicit_target;projectile_target_table=table;
                        projectile_target_type=memory.ptr(explicit_target+build_profile::entity_type);
                    }
                } catch(const std::exception&) {}
            }
            if(projectile_target) {
                try {
                    if(memory.ptr(projectile_target)!=projectile_target_table ||
                       memory.ptr(projectile_target+build_profile::entity_type)!=projectile_target_type ||
                       scalpel::esp_entity_dead(memory,base,projectile_target)) projectile_target=0;
                } catch(const std::exception&) {projectile_target=0;}
            }
            g_esp_locked.store(projectile_target);
            if(assist || memory_ballistic)
                ballistic.tick(memory,pid,view,secondary?secondary:primary,ordinary_projectiles);
            if(!metadata_logged) {
                const auto camera_vtable=memory.ptr(camera_object);
                std::cerr<<"METADATA world=0x"<<std::hex<<world<<" ui=0x"<<ui
                    <<" camera_object=0x"<<camera_object<<" local_actor=0x"<<actor
                    <<" camera_vtable_rva=0x"<<camera_vtable-base
                    <<" virtual_1a8_rva=0x"<<memory.ptr(camera_vtable+build_profile::virtual_state_slot)-base
                    <<" virtual_15a0_rva=0x"<<memory.ptr(camera_vtable+build_profile::virtual_context_slot)-base
                    <<" virtual_10c8_rva=0x"<<memory.ptr(camera_vtable+build_profile::virtual_fallback_context_slot)-base
                    <<std::dec<<'\n';
                const auto graphics=memory.ptr(base+build_profile::graphics_pointer_rva);
                const auto view_address=graphics?memory.ptr(graphics+build_profile::active_camera):0;
                if(view_address) {
                    const auto table=memory.ptr(view_address);
                    const auto pos=vector(memory,view_address+build_profile::position);
                    std::cerr<<"VIEW_METADATA camera=0x"<<std::hex<<view_address<<" vtable_rva=0x"<<table-base
                        <<" virtual_70_rva=0x"<<memory.ptr(table+build_profile::camera_transform_slot)-base
                        <<std::dec<<" position="<<pos.x<<','<<pos.y<<','<<pos.z<<'\n';
                }
                log_type_header(memory,camera_object,"camera_entity");
                log_type_header(memory,secondary,"secondary_entity");
                std::cerr<<"SELECTED_WEAPON class="<<weapon_class(memory,lock)<<'\n';
                metadata_logged=true;
            }
            const auto camera=entity(memory,camera_object);
            const auto first=entity(memory,primary);
            const auto second=entity(memory,secondary);
            if(memory.ptr(base+build_profile::world_pointer_rva)!=world ||
               memory.ptr(world+build_profile::ui_pointer)!=ui ||
               memory.ptr(world+build_profile::camera_reference)!=camera_ref ||
               memory.ptr(camera_ref+build_profile::reference_object)!=camera_object ||
               memory.ptr(world+build_profile::local_actor_reference)!=actor_ref ||
               (actor_ref && memory.ptr(actor_ref+build_profile::reference_object)!=actor) ||
               candidate(memory,ui,build_profile::primary_target_reference)!=primary ||
               candidate(memory,ui,build_profile::secondary_target_reference)!=secondary)
                throw std::runtime_error("Sample identity changed");
            const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
            if(ms>100) throw std::runtime_error("Stale sample");
            if(hotkeys && calibrate) {
                if(!calibration_ready) {
                    calibration_ready=true;
                    std::cerr<<"CALIBRATION_READY press F8 in gunner optics\n";
                    MessageBeep(MB_OK);
                }
                if(hotkeys->take_toggle()) {
                    if(calibrator.active()) calibrator.cancel("F8");
                    else calibrator.start(elapsed,view,camera.velocity);
                }
                if(calibrator.update(elapsed,view,camera.velocity)) {calibration_saved=true;break;}
            }
            if(guide) {
                if(!calibration_ready) {
                    calibration_ready=true;
                    std::cerr<<"ASSIST_READY F8=launch Scalpel at ESP lock; up to eight guided flights; Ctrl+Alt+F12=stop\n";
                    MessageBeep(MB_OK);
                }
                if(hotkeys->take_toggle()) {
                    if(!auto_scalpel_enabled) std::cerr<<"LAUNCH_IGNORED Scalpel F8 feature disabled\n";
                    else if(!projectile_target) std::cerr<<"LAUNCH_IGNORED select an ESP box with T first\n";
                    else if(!draining) guide->request(elapsed,world,camera,actor,projectile_target,0,view,lock,shot,true);
                    else std::cerr<<"LAUNCH_IGNORED session duration ended; current missile remains guided\n";
                }
                guide->step(elapsed,world,camera_object,actor,shot,ms*0.001);
                if(!draining && manual_missiles_enabled)
                    guide->adopt(elapsed,world,camera,actor,projectile_target,view,lock,ms*0.001);
            } else if(hotkeys && !calibrate && hotkeys->take_toggle())
                std::cerr<<"LAUNCH_IGNORED guidance features disabled\n";
            if(shell_controller) shell_controller->tick(memory,base,world,camera_object,actor,
                projectile_target,ordinary_projectiles,guide?guide->turret_telemetry(projectile_target):std::nullopt);
            std::cout<<std::fixed<<std::setprecision(6)<<elapsed;
            print_entity(camera); print_entity(first); print_entity(second);
            std::cout<<','<<ms<<",0x"<<std::hex<<lock.state<<std::dec<<','<<lock.index
                <<",0x"<<std::hex<<lock.target<<std::dec<<','<<lock.fraction
                <<','<<shot.fast_count<<','<<shot.own_count;
            print_entity(shot.missile);
            std::cout<<",0x"<<std::hex<<shot.parent<<",0x"<<shot.instigator<<std::dec;
            for(auto v:{view.position,view.forward,view.right,view.up})
                std::cout<<','<<v.x<<','<<v.y<<','<<v.z;
            std::cout<<','<<view.projection_x<<','<<view.projection_y;
            const auto telemetry=guide?guide->telemetry():GuideTelemetry{};
            std::cout<<','<<telemetry.phase<<",0x"<<std::hex<<telemetry.target<<std::dec
                <<','<<telemetry.aim.x<<','<<telemetry.aim.y<<','<<telemetry.aim.z
                <<','<<telemetry.time_to_go<<','<<telemetry.nearest_distance
                <<','<<telemetry.correction.x<<','<<telemetry.correction.y<<','<<telemetry.correction.z
                <<','<<telemetry.target_aim.x<<','<<telemetry.target_aim.y<<','<<telemetry.target_aim.z
                <<','<<telemetry.collision_position.x<<','<<telemetry.collision_position.y<<','<<telemetry.collision_position.z
                <<','<<telemetry.pose_source<<','<<telemetry.pose_delay<<','<<telemetry.native_guidance_phase<<'\n';
            if(shot.missile.address!=previous_missile) {
                std::cerr<<"MISSILE_CHANGE elapsed_s="<<elapsed<<" old=0x"<<std::hex<<previous_missile
                    <<" new=0x"<<shot.missile.address<<std::dec<<" own_count="<<shot.own_count<<'\n';
                previous_missile=shot.missile.address;
                log_type_header(memory,shot.missile.address,"missile");
                if(shot.missile.address) {
                    const auto type=memory.ptr(shot.missile.address+build_profile::entity_type);
                    std::cerr<<"AMMO_CAPABILITY class="<<entity_class(memory,shot.missile.address)
                        <<" point="<<point_guidance_capable(memory,base,shot.missile.address)
                        <<" init_s="<<memory.read<float>(type+build_profile::type_init_time)
                        <<" burn_s="<<memory.read<float>(type+build_profile::type_thrust_time)
                        <<" native_target=0x"<<std::hex<<native_missile_target(memory,shot.missile.address)<<std::dec<<'\n';
                }
            }
            ++good;
        } catch(const std::exception& e) {
            calibrator.cancel(e.what());
            if(guide) {
                hotkeys->take_toggle();
                guide->data_error(elapsed);
                std::cerr<<"ASSIST_FRAME_ERROR "<<e.what()<<'\n';
            }
            ++bad;
            if(bad<=5 || bad%100==0) std::cerr<<"DISCARD "<<e.what()<<'\n';
        }
        Sleep(10);
    }
    guide.reset();
    std::cerr<<"PROBE_COMPLETED samples="<<good<<" discarded="<<bad<<'\n';
    return calibrate ? (calibration_saved?0:1) : (good?0:1);
}
void require(bool value,const char* message) {if(!value) throw std::runtime_error(message);}
// In-process fixture exercises the same sampling/lease code without the game.
struct GuidanceFixtureReader {
    unsigned char* data;
    std::size_t size;
    U64 swap_field{},swap_a{},swap_b{};
    unsigned swap_reads{};
    bool repeat_swap{};
    bool alive() const {return true;}
    void bytes(U64 at,void* destination,DWORD count) const {
        const auto base=reinterpret_cast<U64>(data);
        if(at<base || at-base>size || count>size-(at-base)) throw std::runtime_error("Fixture read out of range");
        std::memcpy(destination,reinterpret_cast<const void*>(at),count);
    }
    template<class T> T read(U64 at) const {T value{};bytes(at,&value,sizeof(value));return value;}
    template<class T> void put(U64 at,const T& value) {
        T checked{};bytes(at,&checked,sizeof(checked));
        std::memcpy(reinterpret_cast<void*>(at),&value,sizeof(value));
    }
    U64 ptr(U64 at) {
        if(at==swap_field && swap_reads && --swap_reads==0) {
            put(at,read<U64>(at)==swap_a?swap_b:swap_a);
            if(repeat_swap) swap_reads=2;
        }
        return read<U64>(at);
    }
};
void guidance_regression_checks() {
    constexpr std::size_t size=0x2300000;
    auto raw=static_cast<unsigned char*>(VirtualAlloc(nullptr,size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    require(raw!=nullptr,"Guidance fixture allocation failed");
    struct Guard {void* p;~Guard(){VirtualFree(p,0,MEM_RELEASE);}} guard{raw};
    GuidanceFixtureReader m{raw,size};
    const auto base=reinterpret_cast<U64>(raw),world=base+0x1000,missile=base+0x10000;
    const U64 parent=base+0x20000,instigator=base+0x21000,vehicle=base+0x22000,actor=base+0x23000;
    const U64 type=base+0x30000,name=base+0x31000,fast=base+0x40000,state_a=base+0x50000,state_b=base+0x51000;
    const std::array<float,3> original{10,20,30},mutated{4000,650,5000},desired{1100,5,2000};
    m.put(base+build_profile::world_pointer_rva,world);
    m.put(world+build_profile::fast_entities+build_profile::collection_array,fast);
    m.put(world+build_profile::fast_entities+build_profile::collection_count,1);
    m.put(fast,missile);
    m.put(parent+build_profile::reference_object,vehicle);
    m.put(instigator+build_profile::reference_object,actor);
    m.put(type+build_profile::entity_type_name,name);
    const char class_name[]="M_Scalpel_AT";
    m.put(name+build_profile::rstring_length,static_cast<unsigned>(sizeof(class_name)));
    std::memcpy(reinterpret_cast<void*>(name+build_profile::rstring_characters),class_name,sizeof(class_name));
    MissileSample shot{};shot.missile.address=missile;shot.parent=vehicle;shot.instigator=actor;
    auto writer=GuideWriter::own_process_fixture();
    const auto reset=[&] {
        m.put(missile,base+build_profile::missile_vtable_rva);
        m.put(missile+build_profile::entity_type,type);
        m.put(type+build_profile::type_manual_control,static_cast<unsigned char>(1));
        m.put(missile+build_profile::projectile_parent,parent);
        m.put(missile+build_profile::projectile_instigator,instigator);
        m.put(missile+build_profile::missile_target_reference,U64{});
        m.put(missile+build_profile::missile_script_controlled,static_cast<unsigned char>(0));
        m.put(missile+build_profile::missile_position_to_follow,original);
        m.put(missile+build_profile::missile_guidance_phase,2);
    };
    using Lease=BasicPointLease<GuidanceFixtureReader,GuideWriter>;
    reset();
    {
        Lease lease(m,*writer,base,world,shot);
        lease.update({1000,2000,5});
        m.put(missile+build_profile::missile_position_to_follow,mutated);
        lease.update({1100,2000,5});
        require(m.read<std::array<float,3>>(missile+build_profile::missile_position_to_follow)==desired,
            "Engine follow-point mutation interrupted guidance");
        m.put(missile+build_profile::missile_position_to_follow,mutated);
    }
    require(m.read<unsigned char>(missile+build_profile::missile_script_controlled)==0 &&
        m.read<std::array<float,3>>(missile+build_profile::missile_position_to_follow)==original,
        "Engine-mutated follow point was not released");
    require(m.read<int>(missile+build_profile::missile_guidance_phase)==2,
        "Ground guidance changed the native flight phase");
    reset();
    {
        Lease lease(m,*writer,base,world,shot,true);
        lease.update({1100,2000,5});
        require(m.read<int>(missile+build_profile::missile_guidance_phase)==3,
            "Air point guidance retained TopDown phase");
        m.put(missile+build_profile::missile_guidance_phase,2);
        lease.update({1100,2000,5});
        require(m.read<int>(missile+build_profile::missile_guidance_phase)==3,
            "Air direct phase was not maintained after an engine rewrite");
    }
    require(m.read<int>(missile+build_profile::missile_guidance_phase)==2 &&
        m.read<unsigned char>(missile+build_profile::missile_script_controlled)==0,
        "Air guidance phase was not restored on release");
    reset();
    m.put(missile+build_profile::missile_guidance_phase,99);
    bool bad_phase=false;
    try {Lease lease(m,*writer,base,world,shot,true);}catch(const std::exception&){bad_phase=true;}
    require(bad_phase && m.read<unsigned char>(missile+build_profile::missile_script_controlled)==0,
        "An unsupported air-guidance phase was modified");
    std::cout<<"PASS: air direct phase/reassertion/rollback, unchanged ground phase and unsupported-phase rejection\n";
    // Guided cannon ATGM uses the same verified Missile layout, independent of name.
    reset();
    const char tank_ammo[]="M_120mm_cannon_ATGM_LG";
    m.put(name+build_profile::rstring_length,static_cast<unsigned>(sizeof(tank_ammo)));
    std::memcpy(reinterpret_cast<void*>(name+build_profile::rstring_characters),tank_ammo,sizeof(tank_ammo));
    m.put(type+build_profile::type_manual_control,static_cast<unsigned char>(0));
    m.put(type+build_profile::type_missile_lock_system,4u);
    require(point_guidance_capable(m,base,missile),"Tank ATGM lock-system capability rejected");
    {
        Lease lease(m,*writer,base,world,shot,true);
        lease.update({1100,2000,5});
        require(m.read<std::array<float,3>>(missile+build_profile::missile_position_to_follow)==desired,
            "Non-Scalpel Missile point update failed");
    }
    m.put(type+build_profile::type_missile_lock_system,0u);
    m.put(type+build_profile::type_manual_control,static_cast<unsigned char>(2));
    require(point_guidance_capable(m,base,missile),"Native nonzero manual-control byte rejected");
    m.put(type+build_profile::type_manual_control,static_cast<unsigned char>(0));
    const U64 native_ref=base+0x80000;
    m.put(native_ref+build_profile::reference_object,vehicle);
    m.put(missile+build_profile::missile_target_reference,native_ref);
    require(native_missile_target(m,missile)==vehicle && !point_guidance_capable(m,base,missile),
        "Native object guidance incorrectly requires point capability");
    m.put(missile+build_profile::missile_target_reference,U64{});
    bool unguided_rejected=false;
    try { Lease lease(m,*writer,base,world,shot,true); } catch(const std::exception&) { unguided_rejected=true; }
    require(unguided_rejected && m.read<unsigned char>(missile+build_profile::missile_script_controlled)==0 &&
        m.read<std::array<float,3>>(missile+build_profile::missile_position_to_follow)==original,
        "Ammo without point capability was modified");
    m.put(missile,base+build_profile::missile_vtable_rva+8);
    m.put(type+build_profile::type_manual_control,static_cast<unsigned char>(1));
    require(!point_guidance_capable(m,base,missile),"Non-Missile native layout was accepted");
    m.put(name+build_profile::rstring_length,static_cast<unsigned>(sizeof(class_name)));
    std::memcpy(reinterpret_cast<void*>(name+build_profile::rstring_characters),class_name,sizeof(class_name));
    std::cout<<"PASS: non-Scalpel tank ATGM lease, unsupported ammo/layout rejection and unchanged ownership guards\n";
    for(unsigned revoked=0;revoked<3;++revoked) {
        if(revoked==1) continue;
        reset();
        {
            Lease lease(m,*writer,base,world,shot,true);lease.update({1000,2000,5});
            m.put(missile+build_profile::missile_position_to_follow,mutated);
            if(revoked==0) m.put(missile+build_profile::missile_script_controlled,static_cast<unsigned char>(0));
            if(revoked==2) m.put(missile+build_profile::entity_type,type+0x100);
            bool rejected=false;
            try {lease.update({1100,2000,5});}catch(const std::exception&){rejected=true;}
            require(rejected,"Revoked guidance identity was accepted");
        }
        require(m.read<std::array<float,3>>(missile+build_profile::missile_position_to_follow)==mutated,
            "Revoked guidance was overwritten during cleanup");
        require(m.read<int>(missile+build_profile::missile_guidance_phase)==3,
            "Revoked air guidance phase was overwritten during cleanup");
    }
    reset();
    const U64 second_missile=base+0x11000;
    m.put(missile+build_profile::simulation_state,state_a);
    m.put(second_missile,base+build_profile::missile_vtable_rva);
    m.put(second_missile+build_profile::simulation_state,state_b);
    m.put(second_missile+build_profile::projectile_parent,parent);
    m.put(second_missile+build_profile::projectile_instigator,instigator);
    m.put(fast+8,second_missile);
    m.put(world+build_profile::fast_entities+build_profile::collection_count,2);
    FastScanner scanner;
    auto pinned_sample=scanner.sample(m,base,world,vehicle,actor,missile);
    require(pinned_sample.own_count==2 && pinned_sample.missile.address==missile,
        "A second missile interrupted the pinned missile sample");
    pinned_sample=scanner.sample(m,base,world,vehicle,actor,second_missile);
    require(pinned_sample.own_count==2 && pinned_sample.missile.address==second_missile,
        "Pinned missile selection depends on collection order");
    require(!scanner.sample(m,base,world,vehicle,actor).missile.address,
        "Ambiguous unpinned missiles were selected");
    require(!scanner.sample(m,base,world,vehicle,actor,base+0x12000).missile.address,
        "A disappeared pinned missile was replaced by another missile");
    m.put(world+build_profile::fast_entities+build_profile::collection_count,1);
    std::cout<<"PASS: two own missiles, pinned identity/order, ambiguous acquisition and no silent missile replacement\n";
    m.put(vehicle+build_profile::simulation_state,state_a);
    m.put(state_a+build_profile::position,std::array<float,3>{1,2,3});
    m.put(state_b+build_profile::position,std::array<float,3>{4,5,6});
    m.swap_field=vehicle+build_profile::simulation_state;m.swap_a=state_a;m.swap_b=state_b;m.swap_reads=2;
    const auto sample=entity(m,vehicle);
    require(sample.state==state_b && sample.position.x==4 && sample.position.y==6 && sample.position.z==5,
        "State-buffer swap did not retry with consistent coordinates");
    m.swap_reads=2;m.repeat_swap=true;
    bool transient=false;
    try {entity(m,vehicle);}catch(const SampleChanged&){transient=true;}
    require(transient,"Repeated state-buffer swaps were not classified as transient");
    m.repeat_swap=false;m.swap_reads=0;
    m.put(vehicle+build_profile::simulation_state,state_a);
    const U64 shape=base+0x70000,table=base+build_profile::car_epe_vtable_rva;
    m.put(vehicle,table);
    m.put(table+build_profile::aim_position_slot,base+build_profile::vehicle_aim_getter_rva);
    m.put(vehicle+build_profile::entity_simulation_type,shape);
    m.put(shape+build_profile::shape_aim_model,std::array<float,3>{-1,-0.5f,-2});
    m.put(state_a+build_profile::position,std::array<float,3>{100,200,300});
    m.put(state_a+build_profile::state_right,std::array<float,3>{1,0,0});
    m.put(state_a+build_profile::state_up,std::array<float,3>{0,1,0});
    m.put(state_a+build_profile::state_forward,std::array<float,3>{0,0,1});
    auto aimed=vehicle_aim_position(m,base,entity(m,vehicle));
    require((aimed-Vec3{99,298,199.5}).norm()<1e-9,"Native aim model/world axis conversion failed");
    m.put(state_a+build_profile::state_right,std::array<float,3>{0,0,-1});
    m.put(state_a+build_profile::state_forward,std::array<float,3>{1,0,0});
    aimed=vehicle_aim_position(m,base,entity(m,vehicle));
    require((aimed-Vec3{98,301,199.5}).norm()<1e-9,"Rotated native aim-point transform failed");
    m.put(vehicle+build_profile::entity_simulation_type,U64{});
    aimed=vehicle_aim_position(m,base,entity(m,vehicle));
    require((aimed-Vec3{100,300,200}).norm()<1e-9,"Native no-shape aim fallback failed");
    for(const auto profile:{AimModule::engine,AimModule::cockpit,AimModule::wing,AimModule::tail,AimModule::center})
        require((vehicle_aim_position(m,base,entity(m,vehicle),profile)-Vec3{100,300,200}).norm()<1e-9,
            "Aim module profile fallback mismatch");
    m.put(table+build_profile::aim_position_slot,base+0x123456);
    bool unsupported=false;
    try {vehicle_aim_position(m,base,entity(m,vehicle));}catch(const std::runtime_error&){unsupported=true;}
    require(unsupported,"Unknown native aim getter was accepted");
    m.put(table+build_profile::aim_position_slot,base+build_profile::vehicle_aim_getter_rva);
    m.put(table+build_profile::virtual_state_slot,base+build_profile::render_state_getter_rva);
    m.put(vehicle+build_profile::entity_simulation_type,shape);
    m.put(state_a+build_profile::velocity,std::array<float,3>{100,0,0});
    m.put(vehicle+build_profile::render_history_count,3);
    m.put(vehicle+build_profile::interpolation_delay,0.1f);
    m.put(vehicle+build_profile::render_elapsed,0.04f);
    m.put(base+build_profile::render_frame_rva,100u);
    m.put(vehicle+build_profile::render_state_frame,100u);
    m.put(vehicle+build_profile::render_state,state_b);
    m.put(state_b+build_profile::position,std::array<float,3>{94,200,300});
    m.put(state_b+build_profile::state_right,std::array<float,3>{0,0,-1});
    m.put(state_b+build_profile::state_up,std::array<float,3>{0,1,0});
    m.put(state_b+build_profile::state_forward,std::array<float,3>{1,0,0});
    const auto physics=entity(m,vehicle);
    auto collision=collision_entity(m,base,physics);
    require(collision.pose_source==1 && collision.state==state_b && collision.position.x==94,
        "Native collision cache was not selected");
    require((vehicle_aim_position(m,base,collision)-Vec3{92,301,199.5}).norm()<1e-9,
        "Native aim point did not use the interpolated collision transform");
    m.put(vehicle+build_profile::render_state_frame,10u);
    collision=collision_entity(m,base,physics);
    require(collision.pose_source==2 && std::abs(collision.position.x-94)<1e-5,
        "Stale-cache fallback did not use native delay minus elapsed time");
    m.put(vehicle+build_profile::render_elapsed,-0.01f);
    collision=collision_entity(m,base,physics);
    require(collision.pose_source==2 && std::abs(collision.position.x-89)<1e-5,
        "Signed native render elapsed time was incorrectly rejected");
    m.put(vehicle+build_profile::render_elapsed,5.0f);
    collision=collision_entity(m,base,physics);
    require(collision.pose_source==2 && collision.position.x==100,
        "Elapsed time beyond interpolation delay did not select current position");
    m.put(vehicle+build_profile::render_state_frame,100u);
    m.put(vehicle+build_profile::render_elapsed,std::numeric_limits<float>::quiet_NaN());
    collision=collision_entity(m,base,physics);
    require(collision.pose_source==1 && collision.position.x==94,
        "Fresh native collision cache incorrectly depended on elapsed-time fallback");
    m.put(base+build_profile::interpolation_mode_rva,3u);
    collision=collision_entity(m,base,physics);
    require(collision.pose_source==0 && collision.position.x==100,"Disabled interpolation was not respected");
    std::cout<<"PASS: engine follow-point mutation/release, revoked flag/native target/stale identity, state-buffer swap retry and bounded transient rejection\n";
    std::cout<<"PASS: native aim-point transform, coordinate axes, vehicle rotation, no-shape fallback, unsupported getter rejection\n";
    std::cout<<"PASS: collision pose/aim, signed elapsed time, elapsed beyond delay, independent fresh cache and disabled interpolation\n";
}
struct EspFixtureReader : GuidanceFixtureReader {
    std::function<void(U64)> on_read;
    void bytes(U64 at,void* destination,DWORD count) {
        if(on_read) on_read(at);
        GuidanceFixtureReader::bytes(at,destination,count);
    }
    template<class T> T read(U64 at) {
        T value{};
        bytes(at,&value,sizeof(value));
        return value;
    }
};
void esp_regression_checks() {
    constexpr std::size_t size=0x2300000;
    std::vector<unsigned char> storage(size);
    EspFixtureReader m{{storage.data(),size},{}};
    const auto base=reinterpret_cast<U64>(storage.data());
    const U64 world=base+0x10000, graphics=base+0x20000, camera=base+0x21000;
    const U64 array=base+0x30000, object=base+0x31000, state=base+0x32000;
    // A captured enemy-faction vehicle must follow its current occupants.
    const U64 crew_vehicle=base+0x80000, crew_array=base+0x84000;
    const U64 crew_ref=base+0x85000, crew_person=base+0x86000, crew_table=base+0x89000;
    m.put(crew_vehicle+0x468,0); // Enemy origin must not determine friendliness.
    m.put(crew_vehicle+0x1180,crew_array);
    m.put(crew_vehicle+0x1188,2);
    m.put(crew_array,U64{0}); // Empty first seat, ally in another seat.
    m.put(crew_array+16,crew_ref);
    m.put(crew_ref+8,crew_person);
    m.put(crew_person,crew_table);
    m.put(crew_table+4368,base+0xf95dc0);
    m.put(crew_table+build_profile::dead_predicate_slot,base+build_profile::dead_predicate_rva);
    m.put(crew_person+0x468,1);
    require(scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,1),"ESP missed ally in captured vehicle");
    require(!scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,0),"ESP used vehicle faction instead of crew");
    m.put(crew_person+build_profile::entity_death_flags,static_cast<unsigned char>(1));
    require(!scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,1),"ESP treated dead crew as teammates");
    m.put(crew_person+build_profile::entity_death_flags,static_cast<unsigned char>(0));
    m.put(crew_ref+8,U64{0});
    require(!scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,1),"ESP retained departed teammate");
    m.put(crew_vehicle+0x1188,257);
    require(!scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,1),"ESP admitted malformed crew count");
    require(!scalpel::esp_vehicle_has_teammate(m,base,crew_vehicle,-1),"ESP guessed unknown local side");
    std::cout<<"PASS: ESP captured-vehicle crew allegiance, empty seat, dead/departed crew and malformed count\n";
    m.put(base+build_profile::world_pointer_rva,world);
    m.put(base+build_profile::graphics_pointer_rva,graphics);
    m.put(graphics+build_profile::active_camera,camera);
    m.put(camera+build_profile::camera_right,std::array<float,3>{1,0,0});
    m.put(camera+build_profile::camera_up,std::array<float,3>{0,1,0});
    m.put(camera+build_profile::camera_forward,std::array<float,3>{0,0,1});
    m.put(camera+build_profile::camera_projection_x,1.0f);
    m.put(camera+build_profile::camera_projection_y,1.0f);
    m.put(object+build_profile::simulation_state,state);
    m.put(state+build_profile::position,std::array<float,3>{0,0,10});
    m.put(array,object);
    // Fast table empty: the object must come from the ordinary vehicle table.
    const auto first=world+build_profile::esp_collections[1];
    const auto duplicate=world+build_profile::esp_collections[2];
    for(const auto collection:{first,duplicate}) {
        m.put(collection+build_profile::collection_array,array);
        m.put(collection+build_profile::collection_count,1);
    }
    const U64 health_table=base+0x40000,health=base+0x42000;
    m.put(object,health_table);
    m.put(health_table+build_profile::dead_predicate_slot,base+build_profile::dead_predicate_rva);
    m.put(object+build_profile::entity_damage_pointer,health);
    m.put(health,0.4f);
    require(!scalpel::esp_entity_dead(m,base,object),"ESP hid wounded living entity");
    m.put(object+build_profile::entity_death_flags,static_cast<unsigned char>(1));
    require(scalpel::esp_entity_dead(m,base,object),"ESP failed death flag predicate");
    m.put(object+build_profile::entity_death_flags,static_cast<unsigned char>(0));
    m.put(health,1.0f);
    require(scalpel::read_esp_snapshot(m,base).entities.empty(),"ESP retained killed entity in snapshot");
    m.put(health,0.0f);
    require(!scalpel::read_esp_snapshot(m,base).entities.empty(),"ESP failed to restore revived entity");
    std::cout<<"PASS: ESP death flag, fatal damage, wounded alive and revival filtering\n";
    auto snapshot=scalpel::read_esp_snapshot(m,base);
    require(snapshot.entities.size()==1 && snapshot.entities[0].address==object,
        "ESP ordinary collections missing or duplicate emitted");
    const auto point=scalpel::esp_project(snapshot.camera,snapshot.entities[0].position,1920,1080);
    require(point.visible && point.x==960 && point.y==540,"ESP forward point projection failed");
    const U64 moved_array=base+0x33000, other=base+0x34000;
    m.put(moved_array,object);
    m.put(moved_array+sizeof(U64),other);
    m.put(other+build_profile::simulation_state,state);
    bool moved=false;
    m.on_read=[&](U64 at) {
        if(at!=array || moved) return;
        moved=true;
        m.put(first+build_profile::collection_array,moved_array);
        m.put(first+build_profile::collection_count,2);
    };
    snapshot=scalpel::read_esp_snapshot(m,base);
    require(moved && snapshot.entities.size()==2 && snapshot.entities[1].address==other,
        "ESP did not retry the collection that changed while copying");
    m.on_read={};
    m.put(first+build_profile::collection_array,array);
    m.put(first+build_profile::collection_count,1);

    const std::array tracked{scalpel::EspTrackedEntity{object,0,{}}};
    const auto motion=state+build_profile::position;
    unsigned reads=0, retries=0;
    m.on_read=[&](U64 at) {
        if(at!=motion || ++reads!=1) return;
        constexpr float cosine=0.8660254f;
        m.put(camera+build_profile::camera_right,std::array<float,3>{cosine,0,-0.5f});
        m.put(camera+build_profile::camera_forward,std::array<float,3>{0.5f,0,cosine});
    };
    snapshot=scalpel::read_esp_frame(m,base,world,tracked,[](auto&) {},&retries);
    const auto rotated=scalpel::esp_project(snapshot.camera,snapshot.entities[0].position,1920,1080);
    require(reads==1 && retries==0 && rotated.visible && rotated.y==540 &&
        std::abs(rotated.x-960*(1-1/std::sqrt(3.0)))<1e-4,
        "ESP paired an old camera transform with the object sample during rotation");

    reads=0;
    retries=0;
    m.on_read=[&](U64 at) {
        if(at!=motion || ++reads!=1) return;
        m.put(base+build_profile::render_frame_rva,1u);
        m.put(motion,std::array<float,3>{1,0,10});
    };
    snapshot=scalpel::read_esp_frame(m,base,world,tracked,[](auto&) {},&retries);
    require(retries==0 && reads==1 && snapshot.entities[0].position.x==1,
        "ESP discarded fresh entity data solely because the render frame advanced");

    reads=0;
    retries=0;
    m.on_read=[&](U64 at) {
        if(at==camera+build_profile::camera_right) m.put(camera+build_profile::position,std::array<float,3>{float(++reads),0,0});
    };
    bool unstable=false;
    try { scalpel::read_esp_frame(m,base,world,tracked,[](auto&) {},&retries); }
    catch(const scalpel::EspTransient&) { unstable=true; }
    require(unstable && reads==6 && retries==2,"ESP failed to bound retries for a changing camera");
    m.on_read={};
    // A camera that changes every entity update must still produce fresh frames.
    reads=0; retries=0;
    m.on_read=[&](U64 at) {
        if(at==motion) m.put(camera+build_profile::position,std::array<float,3>{float(++reads),0,0});
    };
    for(unsigned frame=1;frame<=20;++frame) {
        snapshot=scalpel::read_esp_frame(m,base,world,tracked,[](auto&) {},&retries);
        require(snapshot.camera.position.x==frame,"ESP used an old camera during sustained motion");
    }
    require(reads==20 && retries==0,"ESP starved frames during sustained camera motion");
    // Subpixel distant boxes must not blink as fractional screen position changes.
    for(int step=0;step<100;++step) {
        const double x=0.5+step*0.00001;
        const scalpel::EspMarker marker{x,0.5,x+0.0001,0.5002,L"distant",2000};
        const auto rect=scalpel::esp_marker_bounds(marker,1920,1080);
        require(rect.right-rect.left>=4 && rect.bottom-rect.top>=6,
            "ESP subpixel box disappeared after rounding");
    }
    std::cout<<"PASS: ESP sustained camera movement and minimum pixel box size\n";
    m.on_read={};
    m.put(first+build_profile::collection_count,8193);
    bool rejected=false;
    try { scalpel::read_esp_snapshot(m,base); } catch(const std::exception&) { rejected=true; }
    require(rejected,"ESP malformed collection admitted");
    m.put(first+build_profile::collection_count,1);
    m.put(object+build_profile::simulation_state,base+size+0x1000);
    snapshot=scalpel::read_esp_snapshot(m,base);
    require(snapshot.entities.empty(),"ESP inaccessible entity was not skipped");
    std::cout<<"PASS: ESP collection retries, deduplication, count bounds and despawn isolation\n";
    std::cout<<"PASS: ESP rotation without frame starvation, independent render frames, camera-copy retries\n";
}
int self_test() {
    {
        scalpel::EspStyle style;
        scalpel::EspMarker center{0.49,0.48,0.51,0.52,L"Target",100};
        center.entity=0x123400;center.kind=scalpel::EspKind::Vehicle;center.locked=true;
        auto other=center;other.entity=0x456700;other.left=0.45;other.right=0.55;other.top=0.40;
        const std::array markers{other,center};
        require(scalpel::esp_pick_target(markers,style,1920,1080)==center.entity,"ESP reticle selection chose wrong overlapping box");
        style.show_vehicles=false;
        require(!scalpel::esp_pick_target(markers,style,1920,1080),"Hidden vehicle remained selectable");
        style.show_vehicles=true;style.range_m=50;
        require(!scalpel::esp_pick_target(markers,style,1920,1080),"Out-of-range ESP remained selectable");
        style.range_m=5000;style.boxes=false;style.labels=false;style.distances=false;
        require(!scalpel::esp_pick_target(markers,style,1920,1080),"Invisible ESP remained selectable");
        const auto solution=scalpel::preaim_solve({}, {}, {100,1800,30},{30,0,0},900,-0.0001,1);
        require(solution.has_value(),"Pre-fire moving-target solution failed");
        const auto impact=scalpel::preaim_detail::travel(solution->direction*900,solution->time_seconds,-0.0001,1);
        require((impact-Vec3{100,1800,30}-Vec3{30,0,0}*solution->time_seconds).norm()<0.1,"Pre-fire ballistic impact residual too large");
        require(!scalpel::preaim_solve({}, {}, {0,1000,0},{0,2000,0},900,0,1),"Unreachable pre-fire solution accepted");
        std::cout<<"PASS: ESP reticle lock selection/visibility/range and pre-fire ballistic lead\n";
    }
    require(scalpel::futura_carrier_class("O_MBT_02_railgun_F"),"Futura class rejected");
    require(scalpel::tigris_carrier_class("O_APC_Tracked_02_AA_F"),"Tigris class rejected");
    require(!scalpel::tigris_carrier_class("O_MBT_02_cannon_F"),"Unrelated tank classified as Tigris");
    require(scalpel::ordinary_projectile_enabled(build_profile::shot_bullet_vtable_rva,false,true,false,false,true,false),
        "Tigris cannon bullet requires aircraft or aircraft toggle");
    require(scalpel::ordinary_projectile_enabled(build_profile::shot_shell_vtable_rva,false,true,false,false,true,false),
        "Tigris cannon shell rejected");
    require(!scalpel::ordinary_projectile_enabled(build_profile::shot_bullet_vtable_rva,false,true,false,false,false,true),
        "Tigris shell toggle bypassed by aircraft toggle");
    require(!scalpel::ordinary_projectile_enabled(build_profile::missile_vtable_rva,false,true,false,false,true,true),
        "Tigris missile entered cannon writer");
    require(!scalpel::ordinary_projectile_enabled(build_profile::shot_bullet_vtable_rva,false,false,false,false,true,true),
        "Unrelated ground bullets admitted");
    require(scalpel::ordinary_projectile_enabled(build_profile::shot_bullet_vtable_rva,false,false,false,true,false,true),
        "Aircraft bullet regression");
    std::cout<<"PASS: Tigris cannon classes/toggle, missile exclusion and aircraft bullet regression\n";
    require(scalpel::ordinary_target_supported(0x1bde4a0,true),"Ground vehicle rejected for shell/SPG9");
    require(scalpel::ordinary_target_supported(0x1c47140,true),"Tank rejected for shell/SPG9");
    require(scalpel::ordinary_target_supported(0x1bcdb98,true),"Aircraft rejected for shell/SPG9");
    require(!scalpel::ordinary_target_supported(0x1bde4a0,false),"Aircraft bullet target gate widened");
    require(scalpel::ordinary_target_supported(0x1b4dd30,true),"Person target rejected");
    require(scalpel::ordinary_speed_supported(build_profile::shot_shell_vtable_rva,80,false),"Slow grenade dropped");
    require(!scalpel::ordinary_speed_supported(build_profile::shot_shell_vtable_rva,0,false),"Stopped shell admitted");
    require(scalpel::ordinary_speed_supported(build_profile::missile_vtable_rva,80,true),"SPG9 rocket dropped");
    require(!scalpel::ordinary_speed_supported(build_profile::missile_vtable_rva,80,false),"Other slow missile admitted");
    require(scalpel::spg9_carrier_class("B_G_Offroad_01_AT_F") &&
        !scalpel::spg9_carrier_class("B_MBT_01_TUSK_F"),"SPG9 carrier gate failed");
    const auto grenade=scalpel::tank_shell_velocity({},{180,0,0},{300,30,0},{10,0,0},0.01);
    require(grenade && std::abs(grenade->norm()-180)<1e-8,"Low-speed ground intercept failed");
    std::cout<<"PASS: SPG9 carrier, ground/air target gates, low-speed grenades and ground intercept\n";
    require(scalpel::projectile_accuracy_offset(100,{1,0,0}).norm()==0,"Accuracy 100 did not use exact aim point");
    require(scalpel::projectile_accuracy_offset(50,{1,0,0}).norm()==10,"Accuracy 50 dispersion radius failed");
    require(scalpel::projectile_accuracy_offset(0,{1,0,0}).norm()==20,"Accuracy 0 max dispersion failed");
    require(scalpel::projectile_accuracy_offset(80,{1,0,0}).norm()<scalpel::projectile_accuracy_offset(20,{1,0,0}).norm(),"Aim dispersion not monotonic");
    std::cout<<"PASS: per-projectile accuracy offsets, exact aim at 100, monotonic dispersion\n";
    {
        const auto steered=scalpel::tank_shell_velocity({20000,14000,0},{1000,0,0},{21000,14100,100},{0,70,0},0.01);
        require(steered.has_value(),"Tank shell intercept unavailable");
        require(std::abs(steered->norm()-1000)<1e-8,"Tank shell steering changed speed");
        require(std::acos(std::clamp(steered->x/1000,-1.0,1.0))<=0.01500001,"Tank shell exceeded turn limit");
        require(!scalpel::tank_shell_velocity({},{1000,0,0},{1000,0,0},{},0.5),"Tank shell accepted stale dt");
        require(!scalpel::tank_shell_velocity({},{10,0,0},{1000,0,0},{100,0,0},0.01),"Tank shell admitted unreachable target");
        const auto linear=scalpel::tank_shell_velocity({},{1000,0,0},{2000,0,0},{0,250,0},0.1,10);
        const auto manoeuvre=scalpel::tank_shell_velocity({},{1000,0,0},{2000,0,0},{0,250,0},0.1,10,20,{0,40,0});
        require(linear && manoeuvre && manoeuvre->y>linear->y,"Shell manoeuvre prediction omitted target acceleration");
        require(std::abs(manoeuvre->norm()-1000)<1e-8,"Manoeuvre lead changed projectile speed");
        std::cout<<"PASS: tank shell moving-target intercept, world translation, preserved speed and bounded steering\n";
    }
    {
        scalpel::BallisticProfile p{}; auto s=scalpel::ballistic_lead({0,0,0},{900,0,0},{0,0,0},p);
        require(s && std::abs(s->time_seconds-1.0)<1e-6,"ballistic stationary lead failed");
        auto m=scalpel::ballistic_lead({0,0,0},{900,0,0},{0,100,0},p);
        require(m && m->aim.y>90,"ballistic moving lead failed");
        scalpel::BallisticFireGate gate; gate.tick(false,false); gate.release();
        require(!gate.down(),"ballistic fire release failed");
        std::cout<<"PASS: ballistic stationary/moving intercept and fire release\n";
    }
    {
        scalpel::OrdinaryProjectileObservation projectile{0x10000,0x20000,0x30000,0x40000,0x50000,{10,20,30},{100,0,0}};
        scalpel::BallisticMemoryConfig config{};
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,projectile,
            projectile.parent,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::writer_gate,
            "Memory ballistic writer was enabled without CLI gate");
        config.cli_gate=true; config.writer_enabled=true;
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,projectile,
            projectile.parent+8,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::ownership_mismatch,
            "Ownership mismatch was admitted");
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,{},0,0,{100,0,0})==scalpel::BallisticMemoryReject::no_projectile,
            "Despawned projectile was admitted");
        auto nan_projectile=projectile; nan_projectile.velocity.x=std::numeric_limits<double>::quiet_NaN();
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,nan_projectile,
            projectile.parent,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::non_finite,
            "NaN projectile state was admitted");
        auto far_projectile=projectile; far_projectile.position={7000,0,0};
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,far_projectile,
            projectile.parent,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::out_of_range,
            "Out-of-range projectile state was admitted");
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,projectile,
            projectile.parent,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::layout_unconfirmed,
            "Unconfirmed ordinary layout reached a write plan");
        config.layout_confirmed=true;
        require(scalpel::validate_ballistic_memory_request(config,true,true,0x60000,projectile,
            projectile.parent,projectile.instigator,{100,0,0})==scalpel::BallisticMemoryReject::none,
            "Confirmed fixture was rejected");
        std::vector<Vec3> writes;
        scalpel::BallisticRollbackLease lease([&](const Vec3& value){writes.push_back(value);});
        lease.begin(projectile.velocity); lease.update({90,10,0}); lease.release();
        require(writes.size()==2 && writes.back().x==projectile.velocity.x && !lease.active(),
            "Ballistic release did not restore original velocity");
        std::cout<<"PASS: memory ballistic gate, ownership/despawn/NaN/range rejection and rollback\n";
    }
    esp_regression_checks();
    using scalpel::intercept;
    const double stored_600=static_cast<double>(static_cast<float>(600.0/3.6));
    require(scalpel::continuous_position({},{14.33,0,0},{stored_600,0,0},0.0167,
        build_profile::target_limit_mps,0.1,10),"Recorded 600 km/h clustered sample was rejected");
    require(!scalpel::continuous_position({},{1000,0,0},{stored_600,0,0},0.0167,
        build_profile::target_limit_mps,0.1,10),"Large teleport admitted by observation slack");
    require(!scalpel::continuous_position({},{},{},-1,build_profile::target_limit_mps,0.1,10) &&
        !scalpel::continuous_position({},{},{1000.01/3.6,0,0},0.02,build_profile::target_limit_mps,0.1,10),
        "Invalid continuity time/speed admitted");
    require(!scalpel::session_duration_complete(601,600,true) &&
        scalpel::session_duration_complete(601,600,false) &&
        !scalpel::session_duration_complete(599,600,false),"Duration limit interrupted an active flight");
    std::cout<<"PASS: recorded 600 km/h sample jitter, teleport/time/speed rejection and active-flight shutdown drain\n";
    const auto sensor_choice=scalpel::choose_launch_target(0x10000,0x20000);
    const auto reticle_choice=scalpel::choose_launch_target(0,0x20000);
    require(sensor_choice && sensor_choice->address==0x10000 && !sensor_choice->reticle,
        "Native selection lost priority over reticle target");
    require(reticle_choice && reticle_choice->address==0x20000 && reticle_choice->reticle,
        "Reticle target unavailable without a native lock");
    require(!scalpel::choose_launch_target(0,0),"Empty target selection admitted");
    require(scalpel::selection_matches(*reticle_choice,0,0x20000) &&
        !scalpel::selection_matches(*reticle_choice,0,0x30000) &&
        !scalpel::selection_matches(*reticle_choice,0x10000,0x20000),
        "Reticle selection change before firing was not rejected");
    require(scalpel::selection_matches(*sensor_choice,0x10000,0x30000) &&
        !scalpel::selection_matches(*sensor_choice,0,0x10000),"Sensor selection identity guard failed");
    require(scalpel::reticle_aligned({4000,2500,250},{0,1,0},{4000,5500,400},5) &&
        !scalpel::reticle_aligned({},{0,1,0},{1000,1000,0},5) &&
        !scalpel::reticle_aligned({},{0,1,0},{0,-1000,0},5) &&
        !scalpel::reticle_aligned({},{},{0,1000,0},5) &&
        !scalpel::reticle_aligned({},{0,1,0},{0,std::numeric_limits<double>::quiet_NaN(),0},5),
        "Reticle aim-cone/invalid-vector guard failed");
    std::cout<<"PASS: native selection priority, reticle fallback without lock, pre-fire identity and view-cone guards\n";
    const double limit=200.0/3.6;
    const double stored=static_cast<double>(static_cast<float>(limit));
    require(scalpel::speed_within_limit(stored,limit),"Float-rounded 200 km/h target was rejected");
    require(!scalpel::speed_within_limit(200.01/3.6,limit),"Speed-limit tolerance admitted a genuinely faster target");
    require(!scalpel::speed_within_limit(std::numeric_limits<double>::quiet_NaN(),limit),"Non-finite target speed admitted");
    const scalpel::Motor boundary_coast{0,0,0,0,1,2};
    require(intercept({},{300,0,0},{1000,0,0},{0,stored,0}).has_value(),"200 km/h kinematic forecast rejected float-rounded velocity");
    require(scalpel::powered_intercept({},{300,0,0},{1000,0,0},{0,stored,0},boundary_coast).has_value(),
        "200 km/h powered forecast rejected float-rounded velocity");
    std::cout<<"PASS: float-rounded 200 km/h accepted by launch and both forecasts; real over-limit and NaN speeds rejected\n";
    const double fast_stored=static_cast<double>(static_cast<float>(1000.0/3.6));
    require(scalpel::speed_within_limit(fast_stored,build_profile::target_limit_mps),
        "Float-rounded 1000 km/h rejected by configured limit");
    require(!scalpel::speed_within_limit(1000.01/3.6,build_profile::target_limit_mps),
        "1000 km/h configured limit admitted a faster target");
    require(intercept({},{450,0,0},{1000,0,0},{0,fast_stored,0},build_profile::target_limit_mps).has_value(),
        "1000 km/h crossing forecast failed");
    require(scalpel::powered_intercept({},{450,0,0},{1000,0,0},{0,fast_stored,0},boundary_coast,
        build_profile::control_horizon_seconds,build_profile::target_limit_mps).has_value(),
        "1000 km/h powered crossing forecast failed");
    require(scalpel::powered_intercept({0,0,250},{3.4,0,0},{1000,0,150},{0,150.0/3.6,0},
        scalpel::Motor{168,3.5,3.5,0.103,1,1},28,build_profile::target_limit_mps).has_value(),
        "Elevated helicopter forecast failed");
    std::cout<<"PASS: configured 1000 km/h limit/forecasts and elevated 150 km/h helicopter intercept\n";
    const scalpel::Motor drag_coast{0,0,0,0.103,1,2};
    const auto level_route=scalpel::powered_intercept({},{450,0,0},{2000,0,0},{0,stored_600,0},drag_coast,
        28,build_profile::target_limit_mps);
    const auto ascending_route=scalpel::powered_intercept({},{360,0,270},{2000,0,0},{0,stored_600,0},drag_coast,
        28,build_profile::target_limit_mps);
    require(level_route && ascending_route && std::abs(level_route->time_seconds-ascending_route->time_seconds)<1e-9,
        "Straight-route forecast incorrectly retained an infinite ascent pitch");
    std::cout<<"PASS: coasting route to a 600 km/h target does not retain an infinite ascent pitch\n";
    auto e=intercept({0,0,0},{300,0,0},{3000,0,0},{0,0,0});
    require(e && std::abs(e->time_seconds-10)<1e-9,"Stationary intercept failed");
    e=intercept({0,0,0},{300,0,0},{3000,0,0},{0,200.0/3.6,0});
    require(e && e->aim.y>500 && e->residual_metres<1e-8,"200 km/h crossing intercept failed");
    require(!intercept({},{300,0,0},{1000,0,0},{56,0,0}),"Target limit not enforced");
    require(!intercept({},{10,0,0},{1000,0,0},{20,0,0}),"Unreachable receding target accepted");
    require(!intercept({},{},{1000,0,0},{}),"Zero missile speed accepted");
    require(!intercept({},{300,0,0},{1000,0,0},{},56,30,0.2),"Stale sample accepted");
    require(!intercept({},{300,0,0},{std::numeric_limits<double>::quiet_NaN(),0,0},{}),"NaN accepted");
    e=intercept({},{20,0,0},{100,0,0},{-20,0,0});
    require(e && std::abs(e->time_seconds-2.5)<1e-9,"Linear degenerate case failed");
    e=intercept({100,20,5},{400,50,-10},{1000,200,20},{10,20,0},56,30,0.05);
    const auto shifted=intercept(Vec3{100,20,5}+Vec3{400,50,-10}*0.05,{400,50,-10},
        Vec3{1000,200,20}+Vec3{10,20,0}*0.05,{10,20,0});
    require(e && shifted && std::abs(e->time_seconds-shifted->time_seconds)<1e-10,"Latency extrapolation failed");
    std::mt19937 random(20261122);
    std::uniform_real_distribution<double> coordinate(-3000,3000), target(-30,30), speed(100,500);
    unsigned verified=0;
    for(unsigned i=0;i<10000;++i) {
        const Vec3 r{coordinate(random),coordinate(random),coordinate(random)};
        const Vec3 v{target(random),target(random),target(random)};
        const auto result=intercept({},{speed(random),0,0},r,v,56,120);
        require(result.has_value() && result->residual_metres<1e-7,"Random interception residual failed");
        ++verified;
    }
    std::cout<<"PASS: analytic cases, 200 km/h limit, unreachable target, stale/NaN rejection, latency; "
             <<verified<<" deterministic random interception residuals\n";
    const scalpel::Motor coast{0,0,0,0,1,2};
    const auto constant=scalpel::powered_intercept({},{300,0,0},{3000,0,0},{0,50,0},coast);
    const auto analytic=intercept({},{300,0,0},{3000,0,0},{0,50,0});
    require(constant && analytic && std::abs(constant->time_seconds-analytic->time_seconds)<1e-7,
        "Powered solver constant-speed cross-check failed");
    const scalpel::Motor accelerating{100,100,100,0,1,1};
    const auto powered=scalpel::powered_intercept({},{},{1250,0,0},{},accelerating,20);
    require(powered && std::abs(powered->time_seconds-5)<1e-7,"Constant-acceleration analytic cross-check failed");
    auto invalid=accelerating;invalid.scale=std::numeric_limits<double>::quiet_NaN();
    require(!scalpel::powered_intercept({},{},{1000,0,0},{},invalid),"Invalid motor accepted");
    require(!scalpel::powered_intercept({},{300,0,0},{1000,0,0},{60,0,0},coast),"Powered target limit not enforced");
    std::cout<<"PASS: powered forecast vs analytic constant speed/acceleration, invalid motor and speed limit\n";
    auto delayed=accelerating;
    delayed.phase=0;
    delayed.ignition_remaining=2;
    require(scalpel::motor_acceleration(delayed,0,1.99,0)==0 &&
        scalpel::motor_acceleration(delayed,0,2,0)==100,
        "Delayed ignition produced thrust before motor start");
    const auto delayed_hit=scalpel::powered_intercept({},{},{1250,0,0},{},delayed,20);
    require(delayed_hit && std::abs(delayed_hit->time_seconds-7)<0.03,
        "Delayed ignition intercept failed analytic 2s delay + 5s acceleration case");
    delayed.ignition_remaining=std::numeric_limits<double>::quiet_NaN();
    require(!scalpel::valid_motor(delayed),"Invalid ignition countdown accepted");
    std::cout<<"PASS: generic missile delayed ignition, thrust gating and analytic time-to-intercept\n";
    const scalpel::Motor observed_scalpel{168,3.5,3.5,0.103,build_profile::motor_acceleration_scale,1};
    const auto near_scalpel=scalpel::powered_intercept({},{3.4,0,0},{1023,0,0},{},observed_scalpel);
    require(near_scalpel && near_scalpel->time_seconds>3 && near_scalpel->time_seconds<5,
        "Cold launch forecast contradicts recorded 1 km flight (3.72 s); check acceleration units");
    const auto crossing_scalpel=scalpel::powered_intercept({},{3.4,0,0},{1000,0,0},{0,100.0/3.6,0},observed_scalpel);
    require(crossing_scalpel && crossing_scalpel->aim.y>75 && crossing_scalpel->aim.y<140,
        "100 km/h cold-launch lead contradicts observed flight duration");
    const auto far_scalpel=scalpel::powered_intercept({},{3.4,0,0},{2000,0,0},{0,100.0/3.6,0},observed_scalpel);
    require(far_scalpel && far_scalpel->time_seconds>5 && far_scalpel->time_seconds<12,
        "2 km powered/coasting forecast lost a supported target");
    std::cout<<"PASS: recorded-flight acceleration scale; 1km_tgo="<<near_scalpel->time_seconds
        <<" 100kmh_lead_m="<<crossing_scalpel->aim.y<<" 2km_tgo="<<far_scalpel->time_seconds<<'\n';
    const auto refine=[](Vec3 p,Vec3 v,Vec3 t,Vec3 tv) {
        return scalpel::terminal_correction(p,v,t,tv,1,25,0.05,2,3);
    };
    require(refine({},{300,0,0},{500,0,0},{}).correction.norm()<1e-10,
        "Terminal feedback deflected an exact intercept");
    const auto lateral=refine({},{300,0,0},{500,10,0},{});
    const auto opposite=refine({},{300,0,0},{500,-10,0},{});
    require(lateral.correction.y>0 && opposite.correction.y<0 &&
        (lateral.correction+opposite.correction).norm()<1e-10,"Terminal correction sign/symmetry failed");
    const auto lower=refine({},{300,0,0},{500,0,-10},{});
    require(lower.correction.z<0,"Terminal feedback did not correct vertical miss");
    require(refine({},{300,0,0},{500,0,0},{0,27.777777,0}).correction.y>0,
        "Moving-target terminal feedback did not lead crossing motion");
    require(refine({},{300,27.777777,0},{500,0,0},{0,27.777777,0}).correction.norm()<1e-10,
        "Terminal feedback deflected an exact moving-target intercept");
    require(refine({},{-300,0,0},{500,20,0},{}).correction.norm()==0 &&
        refine({},{300,0,0},{3000,20,0},{}).correction.norm()==0,
        "Terminal feedback activated on receding/midcourse trajectory");
    const auto bounded=refine({},{300,0,0},{500,200,100},{});
    require(bounded.correction.norm()<=25.000001,"Terminal correction exceeded bound");
    const auto translated=refine({100,200,30},{300,0,0},{600,210,30},{});
    require((translated.correction-lateral.correction).norm()<1e-10,"Terminal feedback depends on world origin");
    scalpel::TerminalFilter filter;
    filter.update(0,{25,0,0},0.04,100);
    auto previous=Vec3{};
    for(unsigned i=1;i<=100;++i) {
        const auto next=filter.update(i*0.016,{25,0,0},0.04,100);
        require((next-previous).norm()<=1.600001,"Terminal correction exceeded slew rate");
        previous=next;
    }
    require((previous-Vec3{25,0,0}).norm()<0.001,"Terminal filter did not converge");
    std::cout<<"PASS: terminal intercept invariance, correction sign, moving/vertical miss, engagement/bounds, filter slew and convergence\n";
    const auto fixture=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    require(fixture!=nullptr,"Writer fixture allocation failed");
    struct FixtureGuard {unsigned char* value;~FixtureGuard(){VirtualFree(value,0,MEM_RELEASE);}} fixture_guard{fixture};
    std::memset(fixture,0xa5,4096);
    fixture[build_profile::missile_script_controlled]=0;
    const int phase_zero=0,phase_three=3;
    std::memcpy(fixture+build_profile::missile_guidance_phase,&phase_zero,sizeof(phase_zero));
    const std::array<float,3> original{10,20,30},desired{1.25f,-2.5f,3.75f};
    std::memcpy(fixture+build_profile::missile_position_to_follow,original.data(),sizeof(original));
    std::array<unsigned char,4096> expected{};
    std::memcpy(expected.data(),fixture,4096);
    auto writer=GuideWriter::own_process_fixture();
    writer->point(reinterpret_cast<U64>(fixture),desired);
    writer->controlled(reinterpret_cast<U64>(fixture),1);
    writer->guidance_phase(reinterpret_cast<U64>(fixture),phase_three);
    expected[build_profile::missile_script_controlled]=1;
    std::memcpy(expected.data()+build_profile::missile_position_to_follow,desired.data(),sizeof(desired));
    std::memcpy(expected.data()+build_profile::missile_guidance_phase,&phase_three,sizeof(phase_three));
    require(std::memcmp(expected.data(),fixture,4096)==0,"Guidance writer changed adjacent fixture bytes");
    bool rejected=false;
    try {writer->point(reinterpret_cast<U64>(fixture),{0,std::numeric_limits<float>::quiet_NaN(),0});}
    catch(const std::exception&){rejected=true;}
    require(rejected && std::memcmp(expected.data(),fixture,4096)==0,"Invalid point write was not rejected");
    writer->point(reinterpret_cast<U64>(fixture),original);
    writer->controlled(reinterpret_cast<U64>(fixture),0);
    writer->guidance_phase(reinterpret_cast<U64>(fixture),phase_zero);
    expected[build_profile::missile_script_controlled]=0;
    std::memcpy(expected.data()+build_profile::missile_position_to_follow,original.data(),sizeof(original));
    std::memcpy(expected.data()+build_profile::missile_guidance_phase,&phase_zero,sizeof(phase_zero));
    require(std::memcmp(expected.data(),fixture,4096)==0,"Writer fixture restoration failed");
    std::cout<<"PASS: AbiComm writer on own allocated fixture, exact fields, adjacent bytes, NaN rejection, restoration\n";
    guidance_regression_checks();
    return 0;
}
int memory_self_test() {
    SYSTEM_INFO info{}; GetSystemInfo(&info);
    const SIZE_T page=info.dwPageSize;
    auto fixture=static_cast<unsigned char*>(VirtualAlloc(nullptr,page*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    require(fixture!=nullptr,"Reader fixture allocation failed");
    struct Guard {void* p;~Guard(){VirtualFree(p,0,MEM_RELEASE);}} guard{fixture};
    std::memset(fixture,0x5a,page*2);
    DWORD old=0;
    require(VirtualProtect(fixture+page,page,PAGE_NOACCESS,&old)!=FALSE,"Reader protection failed");
    Handle process(OpenProcess(PROCESS_VM_READ|SYNCHRONIZE,FALSE,GetCurrentProcessId()));
    require(process.valid(),"Reader fixture handle failed");
    scalpel::require_process_access(process.value,PROCESS_VM_READ|SYNCHRONIZE,"reader fixture");
    Handle limited(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,GetCurrentProcessId()));
    require(limited.valid(),"Limited-access fixture handle failed");
    bool restricted=false;
    try {scalpel::require_process_access(limited.value,PROCESS_VM_READ,"restricted fixture");}
    catch(const std::exception&) {restricted=true;}
    require(restricted,"Handle missing VM_READ was accepted");
    std::cout<<"PASS: granted process rights queried; limited handle rejected before sampling\n";
    scalpel::UserMemoryReader reader(process.value);
    std::array<unsigned char,32> result{};
    reader.bytes(reinterpret_cast<U64>(fixture),result.data(),static_cast<DWORD>(result.size()));
    for(auto b:result) require(b==0x5a,"Reader byte mismatch");
    const auto saved=result;
    auto rejects=[&](U64 address,void* destination,DWORD size) {
        bool failed=false;
        try {reader.bytes(address,destination,size);} catch(const std::exception&){failed=true;}
        require(failed && result==saved,"Invalid/partial read accepted or destination mutated");
    };
    rejects(reinterpret_cast<U64>(fixture+page-16),result.data(),32);
    rejects(reinterpret_cast<U64>(fixture+page),result.data(),32);
    rejects(0,result.data(),32);
    rejects(0x7ffffffeffff,result.data(),32);
    rejects(reinterpret_cast<U64>(fixture),nullptr,32);
    rejects(reinterpret_cast<U64>(fixture),result.data(),0);
    rejects(reinterpret_cast<U64>(fixture),result.data(),scalpel::UserMemoryReader::max_read+1);
    require(VirtualFree(fixture,0,MEM_RELEASE)!=FALSE,"Reader fixture release failed"); guard.p=nullptr;
    rejects(reinterpret_cast<U64>(fixture),result.data(),32);
    std::cout<<"PASS: ReadProcessMemory exact bytes, partial/inaccessible/freed pages, range/size/null rejection, unchanged destination on failure\n";
    return 0;
}
int kernel_memory_self_test() {
    std::array<unsigned char, 64> fixture{};
    fixture.fill(0x5a);
    scalpel::KernelMemoryReader reader(GetCurrentProcessId());
    std::array<unsigned char, 64> result{};
    reader.bytes(reinterpret_cast<U64>(fixture.data()), result.data(),
        static_cast<DWORD>(result.size()));
    require(result == fixture, "Kernel reader exact read mismatch");
    require(reader.image_base() == reinterpret_cast<U64>(GetModuleHandleW(nullptr)),
        "Kernel reader image base mismatch");
    std::array<unsigned char, 12> writable{};
    writable.fill(0x35);
    std::array<unsigned char, 12> replacement{};
    replacement.fill(0x7b);
    reader.write(reinterpret_cast<U64>(writable.data()), replacement.data(),
        static_cast<DWORD>(replacement.size()));
    require(writable == replacement, "Kernel writer exact write mismatch");
    const auto saved = result;
    bool rejected = false;
    try { reader.bytes(0, result.data(), static_cast<DWORD>(result.size())); }
    catch (const std::exception&) { rejected = true; }
    require(rejected && result == saved, "Kernel reader invalid range changed destination");
    std::cout << "PASS: AbiComm IOCTL exact read/write, image base and invalid range\n";
    return 0;
}
int memory_check() {
    const auto pid=find_game();
    Memory memory(pid);
    const auto base=module_base(pid);
    const auto magic=memory.read<unsigned short>(base);
    if(magic!=0x5a4d) throw std::runtime_error("Target DOS header mismatch");
    std::cout<<"PASS: kernel target read pid="<<pid<<" module_runtime_va=0x"<<std::hex<<base
             <<" MZ=0x"<<magic<<std::dec<<" SHA256="<<build_profile::image_sha256<<'\n';
    return 0;
}
int benchmark() {
    constexpr unsigned count=1000000;
    double checksum=0;
    const auto begin=std::chrono::steady_clock::now();
    for(unsigned i=0;i<count;++i) {
        auto estimate=scalpel::intercept({10,20,300},{250,40,-10},
            {1000+static_cast<double>(i%1000),2000,5},{40,20,0});
        if(estimate) checksum+=estimate->time_seconds;
    }
    const double ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/count;
    std::cout<<std::setprecision(10)<<"BENCHMARK solves="<<count<<" mean_ns="<<ns<<" checksum="<<checksum
             <<" (kinematic solver only, excludes process memory and game sampling)\n";
    constexpr unsigned powered_count=10000;
    const scalpel::Motor motor{168,3.5,3.0,0.103,1,1};
    double powered_checksum=0;
    const auto powered_begin=std::chrono::steady_clock::now();
    for(unsigned i=0;i<powered_count;++i) {
        const auto estimate=scalpel::powered_intercept({},{80,20,0},
            {1000+static_cast<double>(i%1000),200,0},{40,10,0},motor);
        if(estimate) powered_checksum+=estimate->time_seconds;
    }
    const double microseconds=std::chrono::duration<double,std::micro>(
        std::chrono::steady_clock::now()-powered_begin).count()/powered_count;
    std::cout<<"POWERED_BENCHMARK solves="<<powered_count<<" mean_us="<<microseconds
        <<" checksum="<<powered_checksum<<" (longitudinal forecast only, excludes game reads/writes)\n";
    return 0;
}
}
int wmain(int argc,wchar_t** argv) {
    try {
        if(argc==2 && std::wstring_view(argv[1]).rfind(L"--aim-profile=",0)==0) {
            const auto parsed=parse_aim_module(std::wstring_view(argv[1]).substr(14));
            if(!parsed) throw std::runtime_error("Unknown aim profile (engine|cockpit|wing|tail|center)");
            g_aim_module=*parsed;
            std::cout<<"AIM_MODULE profile="<<aim_module_name(g_aim_module)<<" (applies to subsequent client invocation)\n";
            return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--module-check") {
            Memory memory(find_game()); const auto base=module_base(memory.pid());
            const auto snapshot=scalpel::read_esp_snapshot(memory,base);
            for(const auto& e:snapshot.entities) {
                const auto rva=memory.ptr(e.address)-base;
                if(std::find(build_profile::air_target_vtables.begin(),build_profile::air_target_vtables.end(),rva)==build_profile::air_target_vtables.end()) continue;
                std::cout<<"MODEL "<<e.class_name<<'\n';
                try {
                    const auto shape=memory.ptr(e.address+0xc8);
                    const auto engine=module_model_point(memory,shape,AimModule::engine);
                    if(engine) std::cout<<"ENGINE_MODEL_POINT "<<(*engine)[0]<<','<<(*engine)[1]<<','<<(*engine)[2]<<'\n';
                    const int lods=memory.read<unsigned char>(shape+776);
                    for(int lod=0;lod<std::min(lods,64);++lod) {
                        const auto wrapper=memory.ptr(shape+304+8ULL*lod);
                        const auto mesh=wrapper?memory.ptr(wrapper+16):0;
                        if(!mesh) continue;
                        const auto sections=memory.ptr(mesh+504);const int count=memory.read<int>(mesh+512);
                        if(!sections || count<0 || count>4096) continue;
                        for(int i=0;i<count;++i) {
                            const auto section=sections+176ULL*i;
                            try {const auto name=remote_string(memory,memory.ptr(section+64));
                                if((name=="hit_engine" || name=="hitengine") && memory.read<int>(section+16)>0) {
                                    const auto index_ptr=memory.ptr(section+24);
                                    const auto vertex_data=memory.ptr(mesh+40);
                                    std::cout<<"RAW indexptr="<<std::hex<<index_ptr<<" data="<<vertex_data<<std::dec;
                                    try {const auto index=memory.read<int>(index_ptr);const auto vertices=memory.ptr(vertex_data+16);const auto pos=memory.read<std::array<float,3>>(vertices+12ULL*index);std::cout<<" index="<<index<<" xyz="<<pos[0]<<','<<pos[1]<<','<<pos[2];}catch(const std::exception& ex){std::cout<<" error="<<ex.what();}std::cout<<'\n';
                                }
                                if(name.find("engine")!=std::string::npos || name.find("motor")!=std::string::npos || name.find("wing")!=std::string::npos)
                                    std::cout<<"SECTION lod="<<lod<<" name="<<name<<" vertices="<<memory.read<int>(section+16)<<'\n';
                            } catch(const std::exception&) {}
                        }
                    }
                } catch(const std::exception& ex) {std::cout<<"MODEL_ERROR "<<ex.what()<<'\n';}
            }return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--preaim-check") {
            const auto pid=find_game(); Memory memory(pid); const auto base=module_base(pid);
            const auto world=memory.ptr(base+build_profile::world_pointer_rva);
            const auto camera_ref=memory.ptr(world+build_profile::camera_reference);
            const auto vehicle=memory.ptr(camera_ref+8);
            const auto actor=memory.ptr(memory.ptr(world+build_profile::local_actor_reference)+8);
            const auto weapon=weapon_lock(memory,base,vehicle,actor);
            std::cout<<"PREAIM_CONTEXT vehicle="<<entity_class(memory,vehicle)<<" weapon="<<weapon_class(memory,weapon)
                <<" vehicle_rva=0x"<<std::hex<<memory.ptr(vehicle)-base<<" state=0x"<<weapon.state<<std::dec<<'\n';
            if(!weapon.state || weapon.state==vehicle+build_profile::pilot_weapon_state) return 0;
            const auto turret=weapon.state-build_profile::turret_weapon_state;
            const auto table=memory.ptr(turret), type=memory.ptr(turret+80);
            const auto carrier=entity(memory,vehicle);
            const auto root_array=memory.ptr(vehicle+build_profile::aircraft_turrets);
            const auto root_count=memory.read<int>(vehicle+build_profile::aircraft_turret_count);
            const auto states=memory.ptr(carrier.state+216);
            const auto state_count=memory.read<int>(carrier.state+224);
            if(root_count>=0 && root_count<=64 && state_count==root_count) {
                for(int i=0;i<root_count;++i) if(memory.ptr(root_array+static_cast<U64>(i)*8)==turret) {
                    const auto ts=memory.ptr(states+static_cast<U64>(i)*8);
                    const auto angles=memory.read<std::array<float,2>>(ts+16);
                    std::cout<<"PREAIM_PHYSICS turret_state=0x"<<std::hex<<ts<<" vtable_rva=0x"<<memory.ptr(ts)-base<<std::dec
                        <<" pitch="<<angles[0]<<" yaw="<<angles[1]<<'\n';
                }
            }
            const auto view=view_state(memory,base);
            const auto right=vector(memory,carrier.state+8),up=vector(memory,carrier.state+20),forward=vector(memory,carrier.state+32);
            std::cout<<"PREAIM_VIEW local="<<view.forward.dot(right)<<','<<view.forward.dot(forward)<<','<<view.forward.dot(up)<<'\n';
            std::cout<<"PREAIM_TURRET address=0x"<<std::hex<<turret<<" vtable_rva=0x"<<table-base
                <<" type=0x"<<type<<std::dec<<" actor_match="<<(memory.ptr(turret+448)==actor)<<'\n';
            const auto record=memory.ptr(weapon.state+0x120)+static_cast<U64>(weapon.index)*40;
            const auto weapon_type=memory.ptr(record+8),muzzle=memory.ptr(record+24);
            const auto muzzle_type=memory.ptr(muzzle+72),magazine=memory.ptr(muzzle_type+104),ammo=memory.ptr(magazine+40);
            std::cout<<"PREAIM_AMMO magazine_speed="<<memory.read<float>(magazine+132)
                <<" override_speed="<<memory.read<float>(weapon_type+1268)
                <<" friction="<<memory.read<float>(ammo+1016)<<" gravity="<<memory.read<float>(ammo+1024)
                <<" simulation="<<memory.read<int>(ammo+1176)<<" ammo_vtable_rva=0x"<<std::hex<<memory.ptr(ammo)-base<<std::dec<<'\n';
            for(const auto offset:{56,60,68,72,80,84,88,92,372,376})
                std::cout<<"PREAIM_TYPE offset="<<offset<<" value="<<memory.read<float>(type+offset)<<'\n';
            for(const auto offset:{628,632,636,640,644,648,652,684,688})
                std::cout<<"PREAIM_ANGLE offset="<<offset<<" value="<<memory.read<float>(turret+offset)<<'\n';
            std::cout<<"PREAIM_END identity="<<(memory.ptr(turret)==table && memory.ptr(turret+80)==type
                && memory.ptr(turret+448)==actor)<<" writes=0\n";
            return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--weapon-check") {
            const auto pid=find_game(); Memory memory(pid); const auto base=module_base(pid);
            const auto world=memory.ptr(base+build_profile::world_pointer_rva);
            std::cout<<"WEAPON_CONTEXT pid="<<pid<<" world=0x"<<std::hex<<world<<std::dec<<'\n';
            for(const auto field:{build_profile::camera_reference,build_profile::local_actor_reference}) {
                const auto ref=memory.ptr(world+field);
                const auto object=ref?memory.ptr(ref+build_profile::reference_object):0;
                std::cout<<"REFERENCE offset=0x"<<std::hex<<field<<" ref=0x"<<ref<<" object=0x"<<object<<std::dec;
                if(object) std::cout<<" class="<<entity_class(memory,object);
                std::cout<<'\n';
            }
            const auto camera_ref=memory.ptr(world+build_profile::camera_reference);
            const auto actor_ref=memory.ptr(world+build_profile::local_actor_reference);
            const auto vehicle=camera_ref?memory.ptr(camera_ref+build_profile::reference_object):0;
            const auto actor=actor_ref?memory.ptr(actor_ref+build_profile::reference_object):0;
            if(vehicle && actor) {
                const auto weapon=weapon_lock(memory,base,vehicle,actor);
                std::cout<<"SELECTED_WEAPON class="<<weapon_class(memory,weapon)<<" state=0x"<<std::hex<<weapon.state<<std::dec<<" index="<<weapon.index<<'\n';
                FastScanner scanner;const auto shot=scanner.sample(memory,base,world,vehicle,actor);
                if(shot.missile.address) {
                    const auto address=shot.missile.address;
                    const auto type=memory.ptr(address+build_profile::entity_type);
                    std::cout<<"PROJECTILE class="<<entity_class(memory,address)<<" init="<<memory.read<float>(type+build_profile::type_init_time)
                        <<" burn="<<memory.read<float>(type+build_profile::type_thrust_time)<<" remaining="<<memory.read<float>(address+build_profile::missile_motor_remaining)
                        <<" thrust="<<memory.read<float>(address+build_profile::missile_motor_thrust)<<" motor_phase="<<memory.read<int>(address+build_profile::missile_motor_phase)
                        <<" guidance_phase="<<memory.read<int>(address+build_profile::missile_guidance_phase)<<'\n';
                }
            }
            return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--kernel-memory-self-test") return kernel_memory_self_test();
        if(argc==4 && std::wstring_view(argv[1])==L"--native-hen-alloc") {
            const DWORD expected_pid=std::stoul(argv[2]);
            const auto expected_base=std::stoull(argv[3],nullptr,16);
            if(find_game()!=expected_pid) throw std::runtime_error("Arma process changed before native hen allocation");
            scalpel::SharedMemoryDriver driver(expected_pid);
            if(driver.image_base()!=expected_base) throw std::runtime_error("Arma image base changed before native hen allocation");
            const auto cave=driver.allocate(0x1000,PAGE_EXECUTE_READWRITE);
            std::cout<<"NATIVE_HEN_CAVE=0x"<<std::hex<<cave<<'\n';
            return 0;
        }
        if(argc==8 && std::wstring_view(argv[1])==L"--native-hen-run") {
            const DWORD expected_pid=std::stoul(argv[2]);
            const auto expected_base=std::stoull(argv[3],nullptr,16);
            const auto cave=std::stoull(argv[4],nullptr,16);
            const auto entry_offset=std::stoul(argv[5],nullptr,16);
            const auto hook_offset=std::stoul(argv[6],nullptr,16);
            const auto state_offset=std::stoul(argv[7],nullptr,16);
            if(find_game()!=expected_pid) throw std::runtime_error("Arma process changed before native hen execution");
            scalpel::SharedMemoryDriver driver(expected_pid);
            if(driver.image_base()!=expected_base || (cave&0xfff) || entry_offset>=0x1000 ||
               hook_offset>=0x1000 || state_offset>0x1000-96)
                throw std::runtime_error("Native hen execution address changed or is invalid");
            char marker[4]{};
            driver.bytes(cave+0xd0,marker,sizeof(marker));
            if(std::memcmp(marker,"NHEN",sizeof(marker))!=0)
                throw std::runtime_error("Native hen payload marker is missing");
            const HWND window=game_window(expected_pid);
            DWORD owner{};
            const DWORD thread_id=window?GetWindowThreadProcessId(window,&owner):0;
            if(!thread_id || owner!=expected_pid) throw std::runtime_error("Arma window thread is unavailable");
            const HMODULE local_user32=GetModuleHandleW(L"user32.dll");
            if(!local_user32) throw std::runtime_error("Local user32.dll is unavailable");
            Handle process(OpenProcess(PROCESS_QUERY_INFORMATION,FALSE,expected_pid));
            if(!process.valid()) throw winerror("Open Arma for module query");
            struct BasicProcessInfo {
                void* reserved1;
                void* peb;
                void* reserved2[2];
                ULONG_PTR process_id;
                void* reserved3;
            } basic{};
            using QueryProcessInfo=LONG (NTAPI*)(HANDLE,ULONG,void*,ULONG,ULONG*);
            const auto query_process=reinterpret_cast<QueryProcessInfo>(
                GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationProcess"));
            if(!query_process || query_process(process.value,0,&basic,sizeof(basic),nullptr)<0 || !basic.peb)
                throw std::runtime_error("Arma PEB is unavailable");
            std::uint64_t loader{};
            driver.bytes(reinterpret_cast<std::uint64_t>(basic.peb)+0x18,&loader,sizeof(loader));
            if(!loader) throw std::runtime_error("Arma module loader is unavailable");
            const auto module_head=loader+0x20;
            auto remote_module_base=[&](const wchar_t* module_name)->std::uint64_t {
                std::uint64_t link{};
                driver.bytes(module_head,&link,sizeof(link));
                for(unsigned int index=0;link!=module_head && index<256;++index) {
                    if(link<0x10010 || link>0x7ffffffeffff)
                        throw std::runtime_error("Invalid Arma module list pointer");
                    const auto entry=link-0x10;
                    std::uint64_t module_base{},name_buffer{};
                    std::uint16_t name_length{};
                    driver.bytes(entry+0x30,&module_base,sizeof(module_base));
                    driver.bytes(entry+0x58,&name_length,sizeof(name_length));
                    driver.bytes(entry+0x60,&name_buffer,sizeof(name_buffer));
                    if(name_length && !(name_length&1) && name_length<=512 && name_buffer) {
                        std::wstring name(name_length/sizeof(wchar_t),L'\0');
                        try {
                            driver.bytes(name_buffer,name.data(),name_length);
                            if(_wcsicmp(name.c_str(),module_name)==0) return module_base;
                        } catch(const std::runtime_error& error) {
                            // A module may unload while the loader list is being read.
                            if(std::string_view(error.what()).find("NTSTATUS=-2147483635")==std::string_view::npos)
                                throw;
                        }
                    }
                    driver.bytes(link,&link,sizeof(link));
                }
                throw std::runtime_error("Arma module is unavailable: " +
                    std::filesystem::path(module_name).string());
            };
            auto remote_export=[&](HMODULE library,const char* name)->std::uint64_t {
                auto address=GetProcAddress(library,name);
                if(!address) throw std::runtime_error(std::string("Export is missing: ")+name);
                HMODULE source_module{};
                if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|
                                      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                      reinterpret_cast<LPCWSTR>(address),&source_module))
                    throw std::runtime_error(std::string("Export module is unavailable: ")+name);
                wchar_t module_path[MAX_PATH]{};
                if(!GetModuleFileNameW(source_module,module_path,MAX_PATH))
                    throw std::runtime_error(std::string("Export module name is unavailable: ")+name);
                auto module_name=std::filesystem::path(module_path).filename().wstring();
                if(_wcsicmp(module_name.c_str(),L"apphelp.dll")==0) {
                    // AppCompat can redirect GetProcAddress to a local shim that Arma has not loaded.
                    const auto image=reinterpret_cast<const unsigned char*>(library);
                    const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
                    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<=0)
                        throw std::runtime_error(std::string("Invalid export image: ")+name);
                    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
                    if(nt->Signature!=IMAGE_NT_SIGNATURE)
                        throw std::runtime_error(std::string("Invalid export headers: ")+name);
                    const auto& directory=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
                    if(!directory.VirtualAddress || !directory.Size)
                        throw std::runtime_error(std::string("Export directory is missing: ")+name);
                    const auto exports=reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(image+directory.VirtualAddress);
                    const auto names=reinterpret_cast<const DWORD*>(image+exports->AddressOfNames);
                    const auto ordinals=reinterpret_cast<const WORD*>(image+exports->AddressOfNameOrdinals);
                    const auto functions=reinterpret_cast<const DWORD*>(image+exports->AddressOfFunctions);
                    DWORD rva{};
                    for(DWORD index=0;index<exports->NumberOfNames;++index) {
                        if(std::strcmp(reinterpret_cast<const char*>(image+names[index]),name)==0) {
                            rva=functions[ordinals[index]];
                            break;
                        }
                    }
                    if(!rva || (rva>=directory.VirtualAddress &&
                                 rva<directory.VirtualAddress+directory.Size))
                        throw std::runtime_error(std::string("Direct export is unavailable: ")+name);
                    address=reinterpret_cast<FARPROC>(const_cast<unsigned char*>(image)+rva);
                    wchar_t library_path[MAX_PATH]{};
                    if(!GetModuleFileNameW(library,library_path,MAX_PATH))
                        throw std::runtime_error(std::string("Export library name is unavailable: ")+name);
                    module_name=std::filesystem::path(library_path).filename().wstring();
                    source_module=library;
                }
                const auto remote_module=remote_module_base(module_name.c_str());
                char remote_header[2]{};
                driver.bytes(remote_module,remote_header,sizeof(remote_header));
                if(std::memcmp(remote_header,"MZ",sizeof(remote_header))!=0)
                    throw std::runtime_error(std::string("Export module is unavailable in Arma: ")+name);
                const auto remote_address=remote_module+
                    (reinterpret_cast<std::uint64_t>(address)-reinterpret_cast<std::uint64_t>(source_module));
                char remote_code[4]{};
                driver.bytes(remote_address,remote_code,sizeof(remote_code));
                if(std::strcmp(name,"RtlAddFunctionTable")!=0 &&
                   std::memcmp(remote_code,reinterpret_cast<const void*>(address),sizeof(remote_code))!=0)
                    throw std::runtime_error(std::string("Export differs in Arma: ")+name);
                return remote_address;
            };
            struct HookState {
                std::uint64_t set_hook,post_message,unhook,call_next,hook_proc;
                std::uint32_t thread_id,status;
                std::uint64_t hook_handle,window,sleep,add_function_table;
            } state{};
            static_assert(sizeof(HookState)==80);
            state.set_hook=remote_export(local_user32,"SetWindowsHookExW");
            state.post_message=remote_export(local_user32,"PostMessageW");
            state.unhook=remote_export(local_user32,"UnhookWindowsHookEx");
            state.call_next=remote_export(local_user32,"CallNextHookEx");
            state.hook_proc=cave+hook_offset;
            state.thread_id=thread_id;
            state.window=reinterpret_cast<std::uint64_t>(window);
            const HMODULE local_kernel32=GetModuleHandleW(L"kernel32.dll");
            if(!local_kernel32) throw std::runtime_error("Local kernel32.dll is unavailable");
            state.sleep=remote_export(local_kernel32,"Sleep");
            state.add_function_table=remote_export(GetModuleHandleW(L"ntdll.dll"),"RtlAddFunctionTable");
            driver.write(cave+state_offset,&state,sizeof(state));
            driver.flush(cave,0x1000);
            DWORD result{};
            try {
                result=driver.execute(cave+entry_offset);
            } catch(const std::runtime_error& error) {
                if(std::string_view(error.what()).find("NTSTATUS=-1073741643")==std::string_view::npos)
                    throw;
                result=0xC00000B5;
            }
            driver.bytes(cave+state_offset,&state,sizeof(state));
            std::cout<<"NATIVE_HEN_DRIVER_EXEC="<<result<<" HOOK_STATUS="<<state.status
                     <<" THREAD="<<thread_id<<'\n';
            return state.status==1 || state.status==4 ? 0 : 1;
        }
        if(argc==6 && std::wstring_view(argv[1])==L"--native-hen-cleanup") {
            const DWORD expected_pid=std::stoul(argv[2]);
            const auto expected_base=std::stoull(argv[3],nullptr,16);
            const auto cave=std::stoull(argv[4],nullptr,16);
            const auto cleanup_offset=std::stoul(argv[5],nullptr,16);
            if(find_game()!=expected_pid) throw std::runtime_error("Arma process changed before native hen cleanup");
            scalpel::SharedMemoryDriver driver(expected_pid);
            if(driver.image_base()!=expected_base || (cave&0xfff) || cleanup_offset>=0x1000)
                throw std::runtime_error("Native hen cleanup address changed or is invalid");
            char marker[4]{};
            driver.bytes(cave+0xd0,marker,sizeof(marker));
            if(std::memcmp(marker,"NHEN",sizeof(marker))!=0)
                throw std::runtime_error("Native hen payload marker is missing");
            std::cout<<"NATIVE_HEN_DRIVER_CLEANUP="<<driver.execute(cave+cleanup_offset)<<'\n';
            return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--sqf-check") {
            const auto pid=find_game();
            scalpel::SharedMemoryDriver driver(pid);
            const auto base=driver.image_base();
            std::uint64_t context{};
            driver.bytes(base+0x208C080+0x298,&context,sizeof(context));
            std::cout<<"SQF_CONTEXT=0x"<<std::hex<<context<<'\n';
            std::uint64_t game_state{};
            driver.bytes(base+0x208C080,&game_state,sizeof(game_state));
            std::cout<<"SQF_GAME_STATE=0x"<<game_state<<'\n';
            if (game_state) {
                driver.bytes(game_state+0x298,&context,sizeof(context));
                std::cout<<"SQF_GAME_STATE_CONTEXT=0x"<<context<<'\n';
                std::uint64_t registry{};
                driver.bytes(game_state+0x270,&registry,sizeof(registry));
                std::cout<<"SQF_REGISTRY=0x"<<registry<<'\n';
            }
            std::uint64_t world{};
            driver.bytes(base+build_profile::world_pointer_rva,&world,sizeof(world));
            std::cout<<"SQF_WORLD=0x"<<world<<'\n';
            if (world) {
                std::array<std::uint64_t,8> script_list{};
                driver.bytes(world+0x1a70,script_list.data(),static_cast<DWORD>(sizeof(script_list)));
                for (std::size_t i=0;i<script_list.size();++i)
                    std::cout<<"SQF_WORLD_1A"<<std::hex<<(0x70+i*8)<<"=0x"<<script_list[i]<<'\n';
                if (script_list[1] && script_list[2] <= 32) {
                    for (std::uint64_t i=0;i<script_list[2];++i) {
                        std::array<std::uint64_t,2> entry{};
                        driver.bytes(script_list[1]+i*16,entry.data(),static_cast<DWORD>(sizeof(entry)));
                        std::cout<<"SQF_VM["<<i<<"]=0x"<<entry[0]<<",0x"<<entry[1]<<'\n';
                        if (entry[0]) {
                            std::array<std::uint64_t,10> header{};
                            driver.bytes(entry[0],header.data(),static_cast<DWORD>(sizeof(header)));
                            for (std::size_t j=0;j<header.size();++j)
                                std::cout<<"SQF_VM["<<i<<"]+"<<std::hex<<(j*8)<<"=0x"<<header[j]<<'\n';
                        }
                    }
                }
            }
            return context ? 0 : 1;
        }
        if(argc>=2 && std::wstring_view(argv[1])==L"--rabbit") {
            const auto script=std::filesystem::path(argv[0]).parent_path()/L"rabbit\\run_rabbit.py";
            if(!std::filesystem::exists(script)) throw std::runtime_error("RabbitAbiComm script is missing: "+script.string());
            const auto payloadPath = argc >= 3 ? (std::filesystem::path(argv[2]).is_absolute() ? std::filesystem::path(argv[2]) : script.parent_path() / argv[2]) : std::filesystem::path();
            const std::wstring payload = argc >= 3 ? (L" \"" + payloadPath.wstring() + L"\"") : L"";
            const std::wstring command=L"python \""+script.wstring()+L"\""+payload;
            const int result=_wsystem(command.c_str());
            if(result!=0) throw std::runtime_error("RabbitAbiComm failed with exit code "+std::to_string(result));
            return 0;
        }        if(argc==2 && std::wstring_view(argv[1])==L"--memory-self-test") return memory_self_test();
        if(argc==2 && std::wstring_view(argv[1])==L"--esp-check") {
            Memory memory(find_game());
            const auto snapshot=scalpel::read_esp_snapshot(memory,module_base(memory.pid()));
            std::cout<<"ESP_SNAPSHOT_OK entities="<<snapshot.entities.size()<<" camera="
                <<snapshot.camera.position.x<<','<<snapshot.camera.position.y<<','<<snapshot.camera.position.z<<'\n';
            for(const auto& e:snapshot.entities) std::cout<<"ESP_ENTITY "<<e.class_name<<" position="<<e.position.x<<','<<e.position.y<<','<<e.position.z<<'\n';
            return 0;
        }
        if(argc==2 && std::wstring_view(argv[1])==L"--memory-check") return memory_check();
        if(argc==2 && std::wstring_view(argv[1])==L"--self-test") {memory_self_test(); return self_test();}
        if(argc==2 && std::wstring_view(argv[1])==L"--benchmark") return benchmark();
        if(argc==3 && (std::wstring_view(argv[1])==L"--probe" || std::wstring_view(argv[1])==L"--calibrate" || std::wstring_view(argv[1])==L"--assist" || std::wstring_view(argv[1])==L"--memory-ballistic" || std::wstring_view(argv[1])==L"--tank-shell" || std::wstring_view(argv[1])==L"--esp")) {
            std::size_t consumed=0;
            const auto seconds=std::stoul(argv[2],&consumed);
            if(consumed!=std::wcslen(argv[2]) || (seconds==0 && std::wstring_view(argv[1])!=L"--assist") || seconds>600)
                throw std::runtime_error("Probe duration must be 1..600 seconds");
            if(std::wstring_view(argv[1])==L"--esp") return esp_preview(static_cast<unsigned>(seconds));
            return probe(static_cast<unsigned>(seconds),std::wstring_view(argv[1])==L"--calibrate",std::wstring_view(argv[1])==L"--assist",std::wstring_view(argv[1])==L"--memory-ballistic",std::wstring_view(argv[1])==L"--tank-shell");
        }
        std::cout<<"ScalpelAssist experimental point-guidance prototype\n"
            "  --weapon-check (read-only local crew station / selected weapon / live missile)\n  --esp SECONDS (read-only ESP)\n  --esp-check (read-only entity snapshot)\n  --rabbit [SQF] (RabbitAbiComm injector; default Rabbit_F)\n  --self-test\n  --memory-self-test\n  --kernel-memory-self-test\n  --memory-check (read-only target header and build check)\n  --benchmark\n  --probe SECONDS (1..600, read-only CSV)\n"
            "  --calibrate SECONDS (F8=start, Ctrl+Alt+F12=exit; keep mouse still)\n"
            "  --assist SECONDS (F8=launch Scalpel at ESP lock; up to eight guided flights; Ctrl+Alt+F12=exit)\n"
             "  --memory-ballistic SECONDS (explicit diagnostic gate; no writer until ordinary layout is proven)\n"
            "  --aim-profile=engine|cockpit|wing|tail|center (selectionPosition profile; unconfirmed layouts safely use center)\n"
            "Point writes are experimental; native flight physics and TopDown remain active.\n";
        return 2;
    } catch(const std::exception& e) {std::cerr<<"ERROR: "<<e.what()<<'\n'; return 1;}
}










