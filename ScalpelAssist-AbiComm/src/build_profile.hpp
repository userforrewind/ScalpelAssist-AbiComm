#pragma once
#include <cstdint>
#include <cstddef>
#include <string_view>
#include <array>

// Pinned EXE. Read paths were observed live; follow-point writes are experimental.
namespace build_profile {
inline constexpr std::string_view assist_revision = "2026-11-29.scalpel-auto-eight";
inline constexpr std::string_view image_sha256 =
    "3046ad023cffafdf48e1acff4898ca0463295287efa3635665860c4a9683b8bc";
inline constexpr std::uint64_t world_pointer_rva = 0x22116a8;
inline constexpr std::uint64_t camera_reference = 0x2d48;
inline constexpr std::uint64_t local_actor_reference = 0x2d80;
inline constexpr std::uint64_t virtual_state_slot = 0x1a8;
inline constexpr std::uint64_t virtual_context_slot = 0x15a0;
inline constexpr std::uint64_t virtual_fallback_context_slot = 0x10c8;
inline constexpr std::uint64_t reference_object = 8;
inline constexpr std::uint64_t ui_pointer = 0xa78;
inline constexpr std::uint64_t ui_vtable_rva = 0x1c91998;
inline constexpr std::uint64_t primary_target_reference = 0x410;
inline constexpr std::uint64_t secondary_target_reference = 0x418;
inline constexpr std::uint64_t target_info = 0x10;
inline constexpr std::uint64_t target_object_reference = 0x18;
inline constexpr std::uint64_t simulation_state = 0xd0;
// getPosWorldVisual -> slot 0x9c8 (0xe7be30) -> slot 0x1a8 (0xe711c0).
// Cached interpolated state is returned by 0xe63c20, frame-tagged in +0x1b4.
inline constexpr std::uint64_t render_state = 0x1a0;
inline constexpr std::uint64_t render_state_frame = 0x1b4;
inline constexpr std::uint64_t render_history_count = 0x190;
inline constexpr std::uint64_t interpolation_delay = 0x1b0;
// 0xe602a0 uses delay - elapsed to interpolate historical states (state step at +0x50).
inline constexpr std::uint64_t render_elapsed = 0x1c4;
inline constexpr std::uint64_t render_parent_reference = 0x510;
inline constexpr std::uint64_t render_secondary_parent_reference = 0x590;
inline constexpr std::uint64_t render_attached = 0x453;
inline constexpr std::uint64_t render_frame_rva = 0x2251360;
inline constexpr std::uint64_t interpolation_mode_rva = 0x20c2bf8;
inline constexpr std::uint64_t render_state_getter_rva = 0xe711c0;
inline constexpr std::uint64_t position = 0x2c;
inline constexpr std::uint64_t velocity = 0x54;
// AirplaneX turret traversal and playerTargetLock accessors, pinned below.
inline constexpr std::uint64_t airplane_vtable_rva = 0x1b3ba10;
inline constexpr std::uint64_t pilot_actor = 0xe70;
inline constexpr std::uint64_t pilot_weapon_state = 0xb38;
inline constexpr std::uint64_t aircraft_turrets = 0xfb8;
inline constexpr std::uint64_t aircraft_turret_count = 0xfc0;
inline constexpr std::uint64_t turret_actor = 0x1c0;
inline constexpr std::uint64_t turret_weapon_state = 0x88;
inline constexpr std::uint64_t child_turrets = 0x70;
inline constexpr std::uint64_t child_turret_count = 0x78;
inline constexpr std::uint64_t selected_weapon_index = 0x2c;
inline constexpr std::uint64_t weapon_target_reference = 0x68;
inline constexpr std::uint64_t lock_start_tick = 0x80;
inline constexpr std::uint64_t weapons_array = 0x120;
inline constexpr std::uint64_t weapons_count = 0x128;
inline constexpr std::uint64_t weapon_record_size = 40;
inline constexpr std::uint64_t weapon_type_in_record = 8;
inline constexpr std::uint64_t weapon_lock_delay = 0x448;
inline constexpr std::uint64_t weapon_config = 0x20;
// IDA 0xf5e5d0 names these xRotWanted/yRotWanted; 0xf5c2e0 consumes
// them in the native turret actuator. Read live on O_MBT_04_command_F.
inline constexpr std::uint64_t turret_vtable_rva = 0x1c5ac38;
// 0xf128a0 / 0xf54b10 resolve a root TurretVisualState from the
// carrier's current simulation state; native actuator angles are +0x10/+0x14.
inline constexpr std::uint64_t turret_visual_vtable_rva = 0x1c5abf0;
inline constexpr std::uint64_t turret_states = 0xd8;
inline constexpr std::uint64_t turret_states_count = 0xe0;
inline constexpr std::uint64_t turret_physics_angles = 0x10;
inline constexpr std::uint64_t ammo_type_vtable_rva = 0x1c866a0;
inline constexpr std::uint64_t missile_ammo_type_vtable_rva = 0x1c666a0;
inline constexpr std::uint64_t turret_type = 0x50;
inline constexpr std::uint64_t turret_actual_angles = 0x274;
inline constexpr std::uint64_t turret_wanted_angles = 0x27c;
inline constexpr std::uint64_t turret_stabilized = 0x324;
inline constexpr std::uint64_t turret_custom_limits_mode = 0x268;
inline constexpr std::uint64_t turret_custom_limits = 0x258;
inline constexpr std::uint64_t turret_type_pitch_limits = 0x38;
inline constexpr std::uint64_t turret_type_yaw_limits = 0x58;
// 0x10d5fa0 resolves the selected muzzle's magazine/ammo. 0xf90da0
// resolves initSpeed; overrides apply only to native simulation 6/7.
inline constexpr std::uint64_t weapon_record_muzzle = 0x18;
inline constexpr std::uint64_t muzzle_type = 0x48;
inline constexpr std::uint64_t muzzle_magazine_type = 0x68;
inline constexpr std::uint64_t magazine_ammo_type = 0x28;
inline constexpr std::uint64_t magazine_init_speed = 0x84;
inline constexpr std::uint64_t weapon_init_speed = 0x4f4;
inline constexpr std::uint64_t ammo_friction = 0x3f8;
inline constexpr std::uint64_t ammo_gravity = 0x400;
inline constexpr std::uint64_t ammo_simulation = 0x498;
inline constexpr std::uint64_t config_name = 8;
inline constexpr std::uint64_t tick_milliseconds_rva = 0x2251358;
inline constexpr std::uint64_t fast_entities = 0x1c48;
// IDA 0x141130560 / 0x1411340e0: Vehicles and SlowVehicles each
// contain VisibleNear/Far and InvisibleNear/Far collections, stride 200.
inline constexpr std::array<std::uint64_t,10> esp_collections{
    0x1c48, 0x1d18, 0x1de0, 0x1ea8, 0x1f70,
    0x2368, 0x2430, 0x24f8, 0x25c0, 0x2688};
inline constexpr std::uint64_t collection_array = 8;
inline constexpr std::uint64_t collection_count = 0x10;
inline constexpr std::uint64_t missile_vtable_rva = 0x1c289d0;
// ShotShell/ShotBullet ctors 0xe32750/0xe324f0 share base Shot fields.
inline constexpr std::uint64_t shot_shell_vtable_rva = 0x1c23590;
inline constexpr std::uint64_t shot_bullet_vtable_rva = 0x1c25fc0;
inline constexpr std::uint64_t projectile_parent = 0x5b8;
inline constexpr std::uint64_t projectile_instigator = 0x5c8;
inline constexpr std::uint64_t graphics_pointer_rva = 0x221b060;
inline constexpr std::uint64_t active_camera = 0x198;
inline constexpr std::uint64_t camera_transform_slot = 0x70;
// alive callback 0x507c40 -> vtable+0x798 -> 0x13d1d0.
// Man/Soldier and vehicle classes share the same dead predicate.
inline constexpr std::uint64_t dead_predicate_slot = 0x798;
inline constexpr std::uint64_t dead_predicate_rva = 0x13d1d0;
inline constexpr std::uint64_t entity_death_flags = 0x5e4;
inline constexpr std::uint64_t entity_damage_pointer = 0xf0;
inline constexpr std::uint64_t entity_type = 0x170;
inline constexpr std::uint64_t entity_type_name = 0x68;
inline constexpr std::uint64_t camera_right = 8;
inline constexpr std::uint64_t camera_up = 0x14;
inline constexpr std::uint64_t camera_forward = 0x20;
inline constexpr std::uint64_t camera_projection_x = 0x1dc;
inline constexpr std::uint64_t camera_projection_y = 0x1d8;
inline constexpr std::uint64_t rstring_length = 8;
inline constexpr std::uint64_t rstring_characters = 0x10;
// Statically traced native setters. --assist is the only mode that can write them.
inline constexpr std::uint64_t missile_target_reference = 0x758;
inline constexpr std::uint64_t missile_script_controlled = 0x77a;
inline constexpr std::uint64_t missile_position_to_follow = 0x780;
// Dispatcher 0xe3b8f0: phase 2/profile 2 -> TopDown, phase 3 -> direct tracking.
// Direction helper 0xe36ab0 uses +0x780 for manualControl when phase != 2.
inline constexpr std::uint64_t missile_guidance_phase = 0x750;
inline constexpr int direct_guidance_phase = 3;
inline constexpr std::array<std::uint64_t,7> air_target_vtables{
    0x1bcdb98,0x1bcfb10,0x1b3ba10,0x1beb380,0x1bed320,0x1bf0018,0x1bf3af8};
inline constexpr std::uint64_t missile_ignition_remaining = 0x740;
inline constexpr std::uint64_t missile_motor_remaining = 0x744;
inline constexpr std::uint64_t missile_motor_thrust = 0x748;
inline constexpr std::uint64_t missile_motor_phase = 0x74c;
inline constexpr std::uint64_t entity_simulation_type = 0xc8;
// aimPos callback 0x512e10 -> slot 0x6c0 -> 0xef0520 (r9=null) -> 0x120f270.
// Native Car/CarEPE/Tank/TankEPE/Helicopter/HelicopterRTD share this getter.
inline constexpr std::uint64_t aim_position_slot = 0x6c0;
inline constexpr std::uint64_t vehicle_aim_getter_rva = 0xef0520;
inline constexpr std::uint64_t generic_aim_getter_rva = 0x120f270;
inline constexpr std::uint64_t car_epe_vtable_rva = 0x1bde4a0;
inline constexpr std::uint64_t shape_aim_model = 0x94;
inline constexpr std::uint64_t state_right = 8;
inline constexpr std::uint64_t state_up = 0x14;
inline constexpr std::uint64_t state_forward = 0x20;
inline constexpr std::uint64_t simulation_force_scale = 0x5c8;
// The raw +0x5c8 value (42 in captures) is NOT an acceleration multiplier.
// Flight speed derivatives support unit scaling; see acceleration_fit.json evidence.
inline constexpr double motor_acceleration_scale = 1.0;
// Experimental native point-control refinement; current trajectory feedback, in SI units.
inline constexpr double terminal_gain = 1.0;
inline constexpr double terminal_maximum_metres = 25.0;
inline constexpr double terminal_cone_fraction = 0.05;
inline constexpr double terminal_full_seconds = 2.0;
inline constexpr double terminal_start_seconds = 3.0;
inline constexpr double terminal_smoothing_seconds = 0.04;
inline constexpr double terminal_slew_mps = 100.0;
inline constexpr std::uint64_t type_thrust_time = 0x3a4;
inline constexpr std::uint64_t type_init_time = 0x3a0;
// IDA Missile::CanFollowPoint 0xe3ca40: manualControl or lockSystem.
inline constexpr std::uint64_t type_manual_control = 0x3d5;
inline constexpr std::uint64_t type_missile_lock_system = 0x3dc;
inline constexpr std::uint64_t type_air_friction = 0x3f8;
inline constexpr std::string_view scalpel_weapon = "missiles_SCALPEL";
inline constexpr std::string_view scalpel_ammo = "M_Scalpel_AT";
inline constexpr std::string_view scalpel_ammo_hidden = "M_Scalpel_AT_hidden";
inline constexpr std::size_t max_guided_missiles = 8;
inline constexpr double launch_wait_seconds = 2.0;
inline constexpr double control_horizon_seconds = 28.0;
inline constexpr double target_limit_mps = 1000.0 / 3.6;
inline constexpr double max_control_range = 6000.0;
// Existing UI primary target can be available even when Scalpel cannot lock it.
inline constexpr double reticle_launch_cone_degrees = 5.0;
inline constexpr double target_observation_slack_seconds = 0.1;
inline constexpr double target_position_slack_metres = 10.0;
// Read observations and remaining validation limits for the experimental backend.
inline constexpr bool selected_sensor_field_observed = true;
inline constexpr bool radar_lock_verified = false;
inline constexpr bool missile_identity_verified = true;
inline constexpr bool point_write_verified = false;
// No ordinary 30 mm/minigun projectile correction field is proven in this IDB.
// Keep the memory ballistic writer disabled until vtable, owner and field
// semantics are established by a new live/IDA evidence pass.
inline constexpr bool ordinary_projectile_layout_verified = false;
inline constexpr bool mouse_response_calibrated = false;
}
