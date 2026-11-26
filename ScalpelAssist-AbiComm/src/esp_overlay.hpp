#pragma once

#include <Windows.h>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>

namespace scalpel {
enum class EspKind { Unknown, Person, Vehicle, GroundWeapon };
struct EspMarker {
    // Client-relative coordinates, where (1, 1) is the bottom-right corner.
    double left{}, top{}, right{}, bottom{};
    std::wstring label;
    double distance_m = std::numeric_limits<double>::quiet_NaN();
    bool guide_target = false;
    EspKind kind = EspKind::Unknown;
    bool teammate = false;
    bool civilian = false;
    unsigned vehicle_category = 9;
    std::uint64_t entity{};
    bool locked = false;
};

// Pixel bounds retain a visible minimum size for distant/subpixel markers.
RECT esp_marker_bounds(const EspMarker& marker, int width, int height);

struct EspStyle {
    bool show_players = true;
    bool show_vehicles = true;
    bool show_planes = true;
    bool show_helicopters = true;
    bool show_tanks = true;
    bool show_armor = true;
    bool show_cars = true;
    bool show_motorcycles = true;
    bool show_boats = true;
    bool show_submarines = true;
    bool show_parachutes = true;
    bool show_other_vehicles = true;

    bool show_weapons = false;
    bool show_teammates = true;
    bool show_civilians = true;
    bool show_unknown = false;
    bool boxes = true;
    bool labels = true;
    bool distances = true;
    int range_m = 5000; // Zero allows any distance.
    COLORREF color = RGB(185, 230, 129);
    bool guide_enabled = true;
    int guide_radius = 90;
    COLORREF guide_color = RGB(255, 210, 64);
};
std::uint64_t esp_pick_target(std::span<const EspMarker> markers,const EspStyle& style,int width,int height);

// Construct, draw and destroy the overlay on the same thread. Draw regularly
// to follow the supplied top-level host's position and foreground state.
class EspOverlay {
    struct Surface;
    std::unique_ptr<Surface> surface_;
    HWND host_{};
    HWND window_{};
    EspStyle configured_style_;
    bool enabled_{};
    bool presented_empty_{};
    POINT presented_origin_{};
    std::chrono::steady_clock::time_point next_style_read_{};

public:
    explicit EspOverlay(HWND host);
    ~EspOverlay();
    EspOverlay(const EspOverlay&) = delete;
    EspOverlay& operator=(const EspOverlay&) = delete;

    // The default overload uses esp.ini next to the executable.
    bool draw(std::span<const EspMarker> markers);
    bool draw(std::span<const EspMarker> markers, const EspStyle& style);
    std::uint64_t target_at_reticle(std::span<const EspMarker> markers) const;
    void hide();
};
}
