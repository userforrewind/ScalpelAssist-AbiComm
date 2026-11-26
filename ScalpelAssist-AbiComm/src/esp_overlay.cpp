#define NOMINMAX
#include "esp_overlay.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace scalpel {
namespace {
constexpr wchar_t window_class[] = L"ScalpelAssist.EspOverlay";
constexpr COLORREF shadow_color = RGB(21, 32, 43);

[[noreturn]] void fail(const char* operation, DWORD error = GetLastError()) {
    throw std::runtime_error(std::string(operation) + " failed (Win32 " +
        std::to_string(error) + ")");
}

const wchar_t* register_window_class() {
    WNDCLASSW definition{};
    definition.lpfnWndProc = DefWindowProcW;
    definition.hInstance = GetModuleHandleW(nullptr);
    definition.lpszClassName = window_class;
    if (!RegisterClassW(&definition)) fail("RegisterClassW");
    return window_class;
}

void read_style(EspStyle& style, bool& enabled) {
    std::array<wchar_t, 32768> executable{};
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length >= executable.size()) fail("GetModuleFileNameW");
    const auto path = std::filesystem::path(std::wstring_view(executable.data(), length)).parent_path() / L"esp.ini";

    const auto get = [&path](const wchar_t* key, const wchar_t* fallback) {
        std::array<wchar_t, 32> buffer{};
        const auto count = GetPrivateProfileStringW(L"esp", key, fallback, buffer.data(),
            static_cast<DWORD>(buffer.size()), path.c_str());
        return std::wstring(buffer.data(), count);
    };
    enabled = get(L"enabled", L"0") == L"1";
    style.boxes = get(L"boxes", L"1") != L"0";
    style.labels = get(L"labels", L"1") != L"0";
    style.show_players = get(L"show_players", L"1") != L"0";
    style.show_planes = get(L"show_planes", L"1") != L"0";
    style.show_helicopters = get(L"show_helicopters", L"1") != L"0";
    style.show_tanks = get(L"show_tanks", L"1") != L"0";
    style.show_armor = get(L"show_armor", L"1") != L"0";
    style.show_cars = get(L"show_cars", L"1") != L"0";
    style.show_motorcycles = get(L"show_motorcycles", L"1") != L"0";
    style.show_boats = get(L"show_boats", L"1") != L"0";
    style.show_submarines = get(L"show_submarines", L"1") != L"0";
    style.show_parachutes = get(L"show_parachutes", L"1") != L"0";
    style.show_other_vehicles = get(L"show_other_vehicles", L"1") != L"0";
    style.show_vehicles = get(L"show_vehicles", L"1") != L"0";
    style.show_weapons = get(L"show_weapons", L"0") != L"0";
    style.show_teammates = get(L"show_teammates", L"1") != L"0";
    style.show_civilians = get(L"show_civilians", L"1") != L"0";
    style.show_unknown = get(L"show_unknown", L"0") != L"0";
    style.distances = get(L"distances", L"1") != L"0";

    const auto range = get(L"range", L"5000");
    if (!range.empty() && range.size() <= 6 &&
        std::all_of(range.begin(), range.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) {
        const auto value = std::wcstol(range.c_str(), nullptr, 10);
        if (value <= 100000) style.range_m = value;
    }

    const auto color = get(L"color", L"#B9E681");
    if (color.size() == 7 && color.front() == L'#' &&
        std::all_of(color.begin() + 1, color.end(), [](wchar_t c) {
            return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
        })) {
        const auto value = std::wcstoul(color.c_str() + 1, nullptr, 16);
        style.color = RGB((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
    }
    style.guide_enabled = get(L"guide_enabled", L"1") != L"0";
    const auto radius = get(L"guide_radius", L"90");
    if (!radius.empty() && std::all_of(radius.begin(), radius.end(), [](wchar_t c){ return c >= L'0' && c <= L'9'; }))
        style.guide_radius = std::clamp(static_cast<int>(std::wcstol(radius.c_str(), nullptr, 10)), 10, 1000);
    const auto guide_color = get(L"guide_color", L"#FFD240");
    if (guide_color.size() == 7 && guide_color.front() == L'#') {
        const auto value = std::wcstoul(guide_color.c_str() + 1, nullptr, 16);
        style.guide_color = RGB((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
    }
}

}

struct EspOverlay::Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    SIZE extent{};

    ~Surface() {
        if (previous && previous != HGDI_ERROR) SelectObject(dc, previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }

    void create(SIZE size) {
        if (!dc) fail("CreateCompatibleDC");
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size.cx;
        info.bmiHeader.biHeight = -size.cy;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* pixels{};
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!bitmap) fail("CreateDIBSection");
        previous = SelectObject(dc, bitmap);
        if (!previous || previous == HGDI_ERROR) fail("SelectObject");
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        extent = size;
    }

    void clear(COLORREF color) const {
        SetDCBrushColor(dc, color);
        const RECT image{0, 0, extent.cx, extent.cy};
        if (!FillRect(dc, &image, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)))) fail("FillRect");
    }
};

namespace {
struct DpiContext {
    DPI_AWARENESS_CONTEXT previous =
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~DpiContext() { if (previous) SetThreadDpiAwarenessContext(previous); }
};

bool marker_visible(const EspMarker& marker, const EspStyle& style) {
    if (!std::isfinite(marker.left) || !std::isfinite(marker.top) ||
        !std::isfinite(marker.right) || !std::isfinite(marker.bottom) ||
        marker.left >= marker.right || marker.top >= marker.bottom ||
        marker.right <= 0 || marker.bottom <= 0 || marker.left >= 1 || marker.top >= 1) return false;
    if (style.range_m > 0 && marker.distance_m > style.range_m) return false;


    if ((marker.kind==EspKind::Person && !style.show_players) ||
        (marker.kind==EspKind::Vehicle && !style.show_vehicles) ||
        (marker.kind==EspKind::GroundWeapon && !style.show_weapons) ||
        (marker.kind==EspKind::Unknown && !style.show_unknown) ||
        (marker.teammate && !style.show_teammates) ||
        (marker.civilian && !style.show_civilians)) return false;
    const bool categories[]{style.show_planes,style.show_helicopters,style.show_tanks,style.show_armor,style.show_cars,style.show_motorcycles,style.show_boats,style.show_submarines,style.show_parachutes,style.show_other_vehicles};
    if(marker.kind==EspKind::Vehicle && marker.vehicle_category<10 && !categories[marker.vehicle_category]) return false;
    return true;
}
void draw_marker(HDC dc, int width, int height, const EspMarker& marker, const EspStyle& style) {
    if(!marker_visible(marker,style)) return;
    const auto color=marker.locked?RGB(255,48,48):style.color;
    RECT rect=esp_marker_bounds(marker,width,height);
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;

    if (marker.guide_target) { const int cx=(rect.left+rect.right)/2, cy=(rect.top+rect.bottom)/2, radius=std::max(7,style.guide_radius/8); const auto pen=CreatePen(PS_SOLID,2,style.guide_color); const auto old=static_cast<HPEN>(SelectObject(dc,pen)); SelectObject(dc,GetStockObject(HOLLOW_BRUSH)); Ellipse(dc,cx-radius,cy-radius,cx+radius,cy+radius); SelectObject(dc,old); DeleteObject(pen); return; }

    if (style.boxes) {
        auto outline = rect;
        InflateRect(&outline, 1, 1);
        const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, shadow_color);
        FrameRect(dc, &outline, brush);
        SetDCBrushColor(dc, color);
        FrameRect(dc, &rect, brush);
    }

    std::wstring text;
    if (style.labels) text.assign(marker.label, 0, 96);
    if (style.distances && std::isfinite(marker.distance_m) && marker.distance_m >= 0) {
        if (!text.empty()) text += L"  ";
        std::wostringstream distance;
        if (marker.distance_m >= 1000)
            distance << std::fixed << std::setprecision(1) << marker.distance_m / 1000 << L" km";
        else
            distance << std::lround(marker.distance_m) << L" m";
        text += distance.str();
    }
    if (text.empty() || height < 18) return;

    const LONG top = rect.top >= 20 ? rect.top - 20 : std::min(rect.bottom + 2, height - 18L);
    constexpr UINT format = DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
    RECT label{rect.left, top, width, top + 18};
    auto shadow = label;
    OffsetRect(&shadow, 1, 1);
    SetTextColor(dc, shadow_color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &shadow, format);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &label, format);
}
}

RECT esp_marker_bounds(const EspMarker& marker,int width,int height) {
    if(width<=0 || height<=0 || !std::isfinite(marker.left) || !std::isfinite(marker.right) ||
       !std::isfinite(marker.top) || !std::isfinite(marker.bottom) ||
       marker.left>=marker.right || marker.top>=marker.bottom ||
       marker.right<=0 || marker.bottom<=0 || marker.left>=1 || marker.top>=1) return {};
    const auto axis=[](double low,double high,int extent,int minimum) {
        const int first=static_cast<int>(std::lround(std::clamp(low,0.0,1.0)*extent));
        const int last=static_cast<int>(std::lround(std::clamp(high,0.0,1.0)*extent));
        const int size=std::clamp(last-first,std::min(minimum,extent),extent);
        const int origin=std::clamp((first+last-size)/2,0,extent-size);
        return std::pair{origin,origin+size};
    };
    const auto x=axis(marker.left,marker.right,width,4);
    const auto y=axis(marker.top,marker.bottom,height,6);
    return {x.first,y.first,x.second,y.second};
}

EspOverlay::EspOverlay(HWND host) : host_(host) {
    if (!IsWindow(host_) || GetAncestor(host_, GA_ROOT) != host_)
        throw std::invalid_argument("Overlay host must be a valid top-level window");
    read_style(configured_style_, enabled_);
    next_style_read_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    static const auto class_name = register_window_class();
    DpiContext dpi;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
        WS_EX_TOPMOST, class_name, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    if (!window_) fail("CreateWindowExW");
}

EspOverlay::~EspOverlay() { DestroyWindow(window_); }

void EspOverlay::hide() {
    if (IsWindowVisible(window_)) ShowWindow(window_, SW_HIDE);
}

std::uint64_t EspOverlay::target_at_reticle(std::span<const EspMarker> markers) const {
    if(!enabled_ || !host_) return 0;
    RECT viewport{}; if(!GetClientRect(host_,&viewport) || viewport.right<=0 || viewport.bottom<=0) return 0;
    return esp_pick_target(markers,configured_style_,viewport.right,viewport.bottom);
}
std::uint64_t esp_pick_target(std::span<const EspMarker> markers,const EspStyle& style,int width,int height) {
    if(width<=0 || height<=0 || (!style.boxes && !style.labels && !style.distances)) return 0;
    const int cx=width/2,cy=height/2;
    double best=std::numeric_limits<double>::infinity(); std::uint64_t result=0;
    for(const auto& marker:markers) {
        if(!marker.entity || marker.guide_target || !marker_visible(marker,style) ||
           (marker.kind!=EspKind::Person && marker.kind!=EspKind::Vehicle)) continue;
        const auto rect=esp_marker_bounds(marker,width,height);
        if(cx<rect.left-6 || cx>rect.right+6 || cy<rect.top-6 || cy>rect.bottom+6) continue;
        const double dx=(rect.left+rect.right)*0.5-cx,dy=(rect.top+rect.bottom)*0.5-cy;
        const double score=dx*dx+dy*dy;
        if(score<best) {best=score;result=marker.entity;}
    }
    return result;
}
bool EspOverlay::draw(std::span<const EspMarker> markers) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= next_style_read_) {
        read_style(configured_style_, enabled_);
        next_style_read_ = now + std::chrono::milliseconds(250);
    }
    if (enabled_) return draw(markers, configured_style_);
    hide();
    return false;
}

bool EspOverlay::draw(std::span<const EspMarker> markers, const EspStyle& style) {
    DpiContext dpi;
    RECT client{};
    POINT origin{};
    if ((!style.boxes && !style.labels && !style.distances) ||
        GetForegroundWindow() != host_ || !IsWindowVisible(host_) || IsIconic(host_) ||
        !GetClientRect(host_, &client) || !ClientToScreen(host_, &origin) ||
        client.right <= 0 || client.bottom <= 0) {
        hide();
        return false;
    }

    const bool shown = IsWindowVisible(window_) != FALSE;
    if (markers.empty() && !shown) return false;
    SIZE extent{client.right, client.bottom};
    if (!surface_ || surface_->extent.cx != extent.cx || surface_->extent.cy != extent.cy) {
        auto surface = std::make_unique<Surface>();
        surface->create(extent);
        surface_ = std::move(surface);
        presented_empty_ = false;
    }
    if (markers.empty() && presented_empty_ &&
        origin.x == presented_origin_.x && origin.y == presented_origin_.y) return false;
    const auto transparent = style.color == RGB(0, 0, 0) ? RGB(1, 0, 0) : RGB(0, 0, 0);
    surface_->clear(transparent);
    if (style.guide_enabled) {
        const int cx = extent.cx / 2, cy = extent.cy / 2, r = style.guide_radius;
        HPEN pen = CreatePen(PS_SOLID, 2, style.guide_color);
        HGDIOBJ old = SelectObject(surface_->dc, pen);
        Ellipse(surface_->dc, cx-r, cy-r, cx+r, cy+r);
        MoveToEx(surface_->dc, cx-8, cy, nullptr); LineTo(surface_->dc, cx+8, cy);
        MoveToEx(surface_->dc, cx, cy-8, nullptr); LineTo(surface_->dc, cx, cy+8);
        SelectObject(surface_->dc, old); DeleteObject(pen);
    }
    for (const auto& marker : markers) draw_marker(surface_->dc, extent.cx, extent.cy, marker, style);
    POINT source{};
    if (!UpdateLayeredWindow(window_, nullptr, &origin, &extent, surface_->dc, &source,
            transparent, nullptr, ULW_COLORKEY)) {
        const auto error = GetLastError();
        hide();
        fail("UpdateLayeredWindow", error);
    }
    presented_origin_ = origin;
    presented_empty_ = markers.empty();
    if (!shown) ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}
}

