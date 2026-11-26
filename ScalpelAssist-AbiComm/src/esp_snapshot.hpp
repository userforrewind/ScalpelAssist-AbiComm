#pragma once

// Read-only snapshot primitives. The reader's caller verifies the pinned EXE.
#include "build_profile.hpp"
#include "intercept.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace scalpel {
struct EspCamera {
    Vec3 position, right, up, forward;
    double projection_x{}, projection_y{};
};
struct EspEntity {
    std::uint64_t address{};
    Vec3 position, velocity;
    std::string class_name{};
};
struct EspTrackedEntity {
    std::uint64_t address{}, type{};
    std::string class_name;
};
struct EspPoint { double x{}, y{}; bool visible{}, in_front{}; };
struct EspSnapshot {
    EspCamera camera;
    std::vector<EspEntity> entities;
};

class EspTransient : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline Vec3 esp_vector(const float* v) {
    // Arma's engine vector order is [x, vertical-y, z].
    Vec3 out{v[0],v[2],v[1]};
    if(!out.finite()) throw EspTransient("Non-finite ESP vector");
    return out;
}

template<class Reader> std::uint64_t esp_world(Reader& m,std::uint64_t base) {
    if(base<0x10000 || base>0x7ffffffeffff) throw std::runtime_error("Invalid image base");
    return m.ptr(base+build_profile::world_pointer_rva);
}

template<class Reader> bool esp_entity_dead(Reader& m,std::uint64_t base,std::uint64_t address) {
    using namespace build_profile;
    try {
        const auto table=m.ptr(address);
        if(!table || m.ptr(table+dead_predicate_slot)!=base+dead_predicate_rva) return false;
        if(m.template read<unsigned char>(address+entity_death_flags)&1) return true;
        const auto damage=m.ptr(address+entity_damage_pointer);
        if(!damage) return false;
        const auto value=m.template read<float>(damage);
        return std::isfinite(value) && value>=1.0f;
    } catch(const std::exception&) {return false;}
}

// Native Transport side getter 0x140F12220 traverses +0x1180/+0x1188,
// 16-byte entries containing a reference wrapper -> object at +8.
// For ESP, any living member of our side makes the vehicle friendly.
template<class Reader> bool esp_vehicle_has_teammate(Reader& m,std::uint64_t base,
    std::uint64_t vehicle,int own_side) {
    if(own_side<0 || own_side>3) return false;
    try {
        const auto array=m.ptr(vehicle+0x1180);
        const auto count=m.template read<int>(vehicle+0x1188);
        if(!array || count<=0 || count>256) return false;
        bool friendly=false;
        for(int i=0;i<count;++i) {
            try {
                const auto reference=m.ptr(array+static_cast<std::uint64_t>(i)*16);
                const auto occupant=reference?m.ptr(reference+8):0;
                if(!occupant) continue;
                const auto table=m.ptr(occupant);
                if(!table || m.ptr(table+4368)!=base+0xf95dc0) continue;
                if(esp_entity_dead(m,base,occupant)) continue;
                if(m.template read<int>(occupant+0x468)!=own_side) continue;
                if(m.ptr(reference+8)!=occupant ||
                   m.ptr(array+static_cast<std::uint64_t>(i)*16)!=reference) continue;
                friendly=true;
            } catch(const std::exception&) { /* One unstable crew entry must not hide other members. */ }
        }
        return friendly && m.ptr(vehicle+0x1180)==array &&
            m.template read<int>(vehicle+0x1188)==count;
    } catch(const std::exception&) { return false; }
}

class EspCatalogScan {
    std::uint64_t world_;
    std::size_t collection_{}, index_{};
    std::vector<std::uint64_t> addresses_;
    std::unordered_set<std::uint64_t> seen_;
    std::unordered_map<std::uint64_t,std::string> type_names_;

    template<class Reader> void read_collection(Reader& m,std::uint64_t collection) {
        for(int attempt=0;attempt<3;++attempt) {
            const auto count=m.template read<int>(collection+build_profile::collection_count);
            if(count<0 || count>8192) throw std::runtime_error("Invalid ESP collection count");
            const auto array=m.ptr(collection+build_profile::collection_array);
            if(count && !array) continue;
            addresses_.resize(static_cast<std::size_t>(count));
            try {
                if(count) m.bytes(array,addresses_.data(),
                    static_cast<DWORD>(addresses_.size()*sizeof(std::uint64_t)));
            } catch(const std::exception&) {
                // A reallocation can invalidate the source of the bulk read.
                if(m.ptr(collection+build_profile::collection_array)==array &&
                   m.template read<int>(collection+build_profile::collection_count)==count) throw;
                continue;
            }
            if(m.ptr(collection+build_profile::collection_array)==array &&
               m.template read<int>(collection+build_profile::collection_count)==count) return;
        }
        throw EspTransient("ESP collection changed while copying addresses");
    }

    template<class Reader> std::string read_class(Reader& m,std::uint64_t type) {
        if(!type) return {};
        if(const auto found=type_names_.find(type);found!=type_names_.end()) return found->second;
        std::string result;
        const auto name=m.ptr(type+build_profile::entity_type_name);
        const auto size=name?m.template read<unsigned>(name+build_profile::rstring_length):0;
        if(size>1 && size<=128) {
            std::array<char,128> text{};
            m.bytes(name+build_profile::rstring_characters,text.data(),size);
            if(text[size-1]==0) result.assign(text.data(),size-1);
        }
        type_names_.emplace(type,result);
        return result;
    }

public:
    explicit EspCatalogScan(std::uint64_t world):world_(world) {}
    std::vector<EspTrackedEntity> tracked;

    // Bound work between camera samples to one table copy or one candidate per step.
    template<class Reader> bool step(Reader& m) {
        if(index_==addresses_.size()) {
            if(collection_==build_profile::esp_collections.size()) return true;
            read_collection(m,world_+build_profile::esp_collections[collection_]);
            ++collection_;
            index_=0;
            return false;
        }
        const auto address=addresses_[index_++];
        if(!address || !seen_.insert(address).second) return false;
        try {
            const auto type=m.template read<std::uint64_t>(address+build_profile::entity_type);
            std::string class_name;
            try { class_name=read_class(m,type); }
            catch(const std::exception&) { /* A missing label does not hide an entity. */ }
            if(class_name.starts_with("Land_") || class_name.starts_with("ammo_") ||
               class_name.starts_with("#") || class_name=="Logic") return false;
            tracked.push_back({address,type,std::move(class_name)});
        } catch(const std::exception&) { /* Despawn during discovery. */ }
        return false;
    }
};

struct EspCameraFields {
    // Read the contiguous basis and position together, then the two projection fields.
    std::array<float,12> transform;
    std::array<float,2> projection;
    bool operator==(const EspCameraFields&) const = default;
};

template<class Reader> EspCameraFields esp_camera_fields(Reader& m,std::uint64_t camera) {
    using namespace build_profile;
    static_assert(camera_up==camera_right+12 && camera_forward==camera_right+24 &&
        position==camera_right+36 && camera_projection_x==camera_projection_y+4);
    // One driver transfer contains transform AND projection; avoid pairing fields
    // from different render updates across separate IOCTLs.
    constexpr auto floats=(camera_projection_x+sizeof(float)-camera_right)/sizeof(float);
    const auto block=m.template read<std::array<float,floats>>(camera+camera_right);
    EspCameraFields fields{};
    std::copy_n(block.begin(),fields.transform.size(),fields.transform.begin());
    fields.projection={block[(camera_projection_y-camera_right)/sizeof(float)],
        block[(camera_projection_x-camera_right)/sizeof(float)]};
    return fields;
}

inline EspCamera esp_camera(const EspCameraFields& fields) {
    EspCamera c{esp_vector(fields.transform.data()+9),esp_vector(fields.transform.data()),
        esp_vector(fields.transform.data()+3),esp_vector(fields.transform.data()+6),
        fields.projection[1],fields.projection[0]};
    if(std::abs(c.right.norm()-1)>0.01 || std::abs(c.up.norm()-1)>0.01 ||
       std::abs(c.forward.norm()-1)>0.01 || std::abs(c.right.dot(c.up))>0.01 ||
       std::abs(c.right.dot(c.forward))>0.01 || std::abs(c.up.dot(c.forward))>0.01 ||
       !std::isfinite(c.projection_x) || !std::isfinite(c.projection_y) ||
       c.projection_x<=0 || c.projection_y<=0)
        throw EspTransient("Invalid ESP camera basis or projection");
    return c;
}

template<class Reader> void esp_read_entity(Reader& m,const EspTrackedEntity& tracked,
    std::vector<EspEntity>& entities) {
    using namespace build_profile;
    for(int attempt=0;attempt<3;++attempt) {
        try {
            if(m.template read<std::uint64_t>(tracked.address+entity_type)!=tracked.type) return;
            const auto state=m.ptr(tracked.address+simulation_state);
            if(!state) continue;
            constexpr auto velocity_index=(velocity-position)/sizeof(float);
            static_assert((velocity-position)%sizeof(float)==0);
            const auto motion=m.template read<std::array<float,velocity_index+3>>(state+position);
            const auto pos=esp_vector(motion.data()), vel=esp_vector(motion.data()+velocity_index);
            if(pos.norm()>1e7 || vel.norm()>3000) return;
            if(m.ptr(tracked.address+simulation_state)!=state) continue;
            entities.push_back({tracked.address,pos,vel,tracked.class_name});
            return;
        } catch(const std::exception&) { /* A state-buffer swap need not drop an entity. */ }
    }
}

template<class Reader,class ExtraEntities> EspSnapshot read_esp_frame(Reader& m,std::uint64_t base,
    std::uint64_t world,std::span<const EspTrackedEntity> tracked,ExtraEntities collect_extra,
    unsigned* retries=nullptr) {
    using namespace build_profile;
    if(esp_world(m,base)!=world) throw EspTransient("ESP world changed during sample");
    EspSnapshot out;
    out.entities.reserve(tracked.size());
    for(const auto& e:tracked) {
        if(!esp_entity_dead(m,base,e.address)) esp_read_entity(m,e,out.entities);
    }
    collect_extra(out.entities);
    // Entity transforms and the render camera update independently. Requiring
    // the camera to stay bit-identical through ALL entity reads drops good
    // frames during continuous rotation. Validate only the short camera copy.
    for(int attempt=0;;++attempt) {
        try {
            const auto graphics=m.ptr(base+graphics_pointer_rva);
            const auto camera=graphics?m.ptr(graphics+active_camera):0;
            if(!camera) throw std::runtime_error("Active camera unavailable");
            const auto frame=m.template read<unsigned>(base+render_frame_rva);
            const auto before=esp_camera_fields(m,camera);
            const auto after=esp_camera_fields(m,camera);
            if(m.template read<unsigned>(base+render_frame_rva)!=frame || before!=after ||
               m.ptr(base+graphics_pointer_rva)!=graphics || m.ptr(graphics+active_camera)!=camera ||
               esp_world(m,base)!=world)
                throw EspTransient("ESP camera changed during camera copy");
            out.camera=esp_camera(after);
            return out;
        } catch(const EspTransient&) {
            if(attempt==2) throw;
            if(retries) ++*retries;
        }
    }
}

template<class Reader> EspSnapshot read_esp_snapshot(Reader& m,std::uint64_t base) {
    const auto world=esp_world(m,base);
    if(!world) throw std::runtime_error("World pointer unavailable");
    EspCatalogScan scan(world);
    while(!scan.step(m)) {}
    return read_esp_frame(m,base,world,scan.tracked,[](auto&) {});
}

inline EspPoint esp_project(const EspCamera& c,Vec3 world,double width,double height) {
    if(!world.finite() || !std::isfinite(width) || !std::isfinite(height) || width<=0 || height<=0)
        return {};
    const auto d=world-c.position;
    const double depth=d.dot(c.forward);
    if(!std::isfinite(depth) || depth<=0.01) return {};
    const double x=width*0.5+(d.dot(c.right)/depth)*c.projection_x*width*0.5;
    const double y=height*0.5-(d.dot(c.up)/depth)*c.projection_y*height*0.5;
    if(!std::isfinite(x) || !std::isfinite(y)) return {};
    return {x,y,x>=0&&x<=width&&y>=0&&y<=height,true};
}
}
