#pragma once

#include "intercept.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace scalpel {

// This is deliberately an observation type. The ordinary projectile layout is
// not confirmed for the pinned Arma build, so no offset is embedded here.
struct OrdinaryProjectileObservation {
    std::uint64_t address{};
    std::uint64_t vtable{};
    std::uint64_t parent{};
    std::uint64_t instigator{};
    std::uint64_t state{};
    Vec3 position{};
    Vec3 velocity{};

    bool finite() const {
        return address != 0 && vtable != 0 && state != 0 &&
            position.finite() && velocity.finite() &&
            position.norm() <= 1.0e7 && velocity.norm() <= 3000.0;
    }
};

enum class BallisticMemoryReject {
    none,
    writer_gate,
    no_focus,
    fire_released,
    no_target,
    no_projectile,
    ownership_mismatch,
    projectile_despawned,
    non_finite,
    out_of_range,
    layout_unconfirmed
};

inline std::string_view ballistic_memory_reject_name(BallisticMemoryReject reason) {
    switch(reason) {
    case BallisticMemoryReject::none: return "none";
    case BallisticMemoryReject::writer_gate: return "writer_gate";
    case BallisticMemoryReject::no_focus: return "no_focus";
    case BallisticMemoryReject::fire_released: return "fire_released";
    case BallisticMemoryReject::no_target: return "no_target";
    case BallisticMemoryReject::no_projectile: return "no_projectile";
    case BallisticMemoryReject::ownership_mismatch: return "ownership_mismatch";
    case BallisticMemoryReject::projectile_despawned: return "projectile_despawned";
    case BallisticMemoryReject::non_finite: return "non_finite";
    case BallisticMemoryReject::out_of_range: return "out_of_range";
    default: return "layout_unconfirmed";
    }
}

struct BallisticMemoryConfig {
    bool cli_gate{};
    bool writer_enabled{};
    bool layout_confirmed{};
    double max_range_metres{6000.0};
};

struct BallisticMemoryPlan {
    std::uint64_t projectile{};
    Vec3 desired_velocity{};
};

inline BallisticMemoryReject validate_ballistic_memory_request(
    const BallisticMemoryConfig& config, bool focused, bool fire_down,
    std::uint64_t target, const OrdinaryProjectileObservation& projectile,
    std::uint64_t expected_parent, std::uint64_t expected_instigator,
    Vec3 desired_velocity) {
    if(!config.cli_gate || !config.writer_enabled) return BallisticMemoryReject::writer_gate;
    if(!focused) return BallisticMemoryReject::no_focus;
    if(!fire_down) return BallisticMemoryReject::fire_released;
    if(!target) return BallisticMemoryReject::no_target;
    if(!projectile.address) return BallisticMemoryReject::no_projectile;
    if(projectile.parent != expected_parent || projectile.instigator != expected_instigator)
        return BallisticMemoryReject::ownership_mismatch;
    if(!projectile.finite() || !desired_velocity.finite()) return BallisticMemoryReject::non_finite;
    if(desired_velocity.norm() > 3000.0 || projectile.position.norm() > config.max_range_metres)
        return BallisticMemoryReject::out_of_range;
    if(!config.layout_confirmed) return BallisticMemoryReject::layout_unconfirmed;
    return BallisticMemoryReject::none;
}

class BallisticRollbackLease {
    std::function<void(const Vec3&)> write_;
    std::optional<Vec3> original_;
    bool active_{};

public:
    explicit BallisticRollbackLease(std::function<void(const Vec3&)> writer)
        : write_(std::move(writer)) {}

    void begin(Vec3 original) {
        if(!original.finite()) throw std::runtime_error("Non-finite ballistic rollback state");
        original_ = original;
        active_ = true;
    }
    void update(Vec3 desired) {
        if(!active_) throw std::runtime_error("Ballistic rollback lease is inactive");
        if(!desired.finite()) throw std::runtime_error("Non-finite ballistic write");
        write_(desired);
    }
    void release() {
        if(active_ && original_) write_(*original_);
        original_.reset();
        active_ = false;
    }
    bool active() const { return active_; }
};

}
