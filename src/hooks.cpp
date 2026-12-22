#include "hooks.hpp"
#include "controls.hpp"
#include "game_string.hpp"
#include "panel.hpp"
#include "sync.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace stakes {
namespace {

// The game's own layouts.
struct Stick { float x, z, height, base; int steps; unsigned id; };
static_assert(sizeof(Stick) == 24);
struct SticksView { const Stick* data; size_t count, capacity; };
struct Surface {
    char areas[0x48];
    const int* order;  // road groups only: stick indices along the road
    size_t order_count, order_capacity;
};
static_assert(sizeof(Surface) == 0x60);

using HeightFn = bool (*)(const SticksView*, const Surface*, const void* tuning, float x, float z, float* out);
using GridFn = void* (*)(void* out, const SticksView*, const Surface*, float spacing, float half_width, float fade);
using CardFn = uint8_t* (*)(uint8_t* card, uint8_t* site);
using HudFn = float (*)(uint8_t* site);  // draws the card, returns its top edge or 0
using StepsFn = void (*)(uint8_t* site, int steps);  // moves the adjusted stick's height mark

constexpr uint32_t kHeight = 0x5861d0, kGrid = 0x58c760, kGridCall = 0x11ca76b;
constexpr uint32_t kHeightCalls[] = {0x58b577, 0x58b5bb, 0x58b5fd, 0x58b64a, 0x58b6b2};
constexpr uint32_t kCard = 0x12bf690, kCardCall = 0x12c1968;
constexpr uint32_t kHud = 0x12c18f0, kHudCall = 0x97af08;
constexpr uint32_t kSteps = 0x11c62f0, kWheelCall = 0x970d91;  // the scroll wheel's call; the arrow keys have their own

// Offsets in the site.
constexpr size_t kGroups = 0x1650, kGroupSize = 0x20, kSurfaces = 0x1750, kAdjustGroup = 0x1b24, kAdjustId = 0x1b28,
                 kGridGroup = 0x16e1c, kAim = 0x24a00, kHeightStep = 0x1a7c;
constexpr size_t kCardDetail = 0x48;  // the card's "cut 0.30 m" line

const MLApi* ml;
HeightFn game_height;
GridFn game_grid;
CardFn game_card;
HudFn game_hud;
StepsFn game_steps;
bool active;  // written once, before the game's code runs

struct Settings {
    RoadSettings road;
    Slope slope;  // for roads whose slope was never set in game
    double fast_step = 0.2;  // metres a scroll notch moves the height mark with the faster key held
    bool operator==(const Settings& o) const {
        return road.corner_radius == o.road.corner_radius && road.half_width == o.road.half_width && slope == o.slope &&
               fast_step == o.fast_step;
    }
};
std::mutex settings_lock;
Settings settings;
SlopeBook slopes;
std::atomic<bool> show_keys{true};
std::atomic<unsigned> version{1};  // moves whenever settings or slopes change

Settings current_settings() {
    std::lock_guard<std::mutex> hold(settings_lock);
    return settings;
}

// A group's sticks in road order; empty unless it is a road.
std::vector<StickKey> road_keys(int group, const SticksView& sticks, const Surface& surface) {
    std::vector<StickKey> keys;
    if (surface.order_count < 2 || !surface.order) return keys;
    for (size_t n = 0; n < surface.order_count; ++n) {
        const int i = surface.order[n];
        if (i < 0 || size_t(i) >= sticks.count) return {};
        keys.push_back({group, sticks.data[i].id, sticks.data[i].x, sticks.data[i].z});
    }
    return keys;
}

struct Cached {
    unsigned version = 0;
    int group = -1;
    std::vector<Stick> sticks;
    std::vector<int> order;
    Settings settings;
    bool sloped = false;
    RoadProfile road{{}, {}};
};

// Null when the group is not a road or the mod has nothing to add to it.
const Cached* road_for(int group, const SticksView* sticks, const Surface* surface) {
    if (!active || surface->order_count < 2 || !surface->order) return nullptr;
    thread_local Cached cache;
    const unsigned now = version.load(std::memory_order_acquire);
    const bool same = cache.version == now && cache.group == group && cache.sticks.size() == sticks->count &&
                      cache.order.size() == surface->order_count &&
                      !std::memcmp(cache.sticks.data(), sticks->data, sticks->count * sizeof(Stick)) &&
                      !std::memcmp(cache.order.data(), surface->order, surface->order_count * sizeof(int));
    if (!same) {
        cache.version = 0;
        cache.group = group;
        cache.sticks.assign(sticks->data, sticks->data + sticks->count);
        cache.order.assign(surface->order, surface->order + surface->order_count);
        cache.settings = current_settings();
        const std::vector<StickKey> keys = road_keys(group, *sticks, *surface);
        if (keys.empty()) return nullptr;
        const std::vector<Slope> cross = slopes.read(keys, cache.settings.slope);
        std::vector<Stake> stakes;
        cache.sloped = false;
        for (size_t i = 0; i < keys.size(); ++i) {
            const double s = cross[i].percent / 100;
            cache.sloped = cache.sloped || s != 0;
            stakes.push_back({{keys[i].x, keys[i].z}, cache.sticks[cache.order[i]].height, cross[i].crown ? 0 : s,
                              cross[i].crown ? s : 0, cross[i].smooth / 100, cross[i].curve_before / 100,
                              cross[i].curve_after / 100, !cross[i].passing});
        }
        cache.road = RoadProfile(stakes, cache.settings.road);
        cache.version = now;
    }
    return (cache.settings.road.corner_radius > 0 || cache.sloped || cache.road.has_hills()) && cache.road.valid() ? &cache : nullptr;
}

// Both calls hand over the group's own place in the site's array, and the two arrays sit at a fixed distance.
int group_of(const SticksView* sticks, const Surface* surface) {
    const ptrdiff_t apart = (const char*)surface - (const char*)sticks;  // 0xf8 + group * 0x40
    const ptrdiff_t n = apart - ptrdiff_t(kSurfaces - kGroups - 8);
    const ptrdiff_t step = sizeof(Surface) - kGroupSize;
    return n >= 0 && n % step == 0 && n / step < 8 ? int(n / step) : -1;
}

std::atomic<uint8_t*> last_site;  // for laying the grid again when another player's slopes arrive

bool height_hook(const SticksView* sticks, const Surface* surface, const void* tuning, float x, float z, float* out) {
    try {
        const int group = group_of(sticks, surface);
        if (group >= 0) last_site = (uint8_t*)sticks - (kGroups + 8) - group * kGroupSize;
        if (const Cached* c = road_for(group, sticks, surface)) {
            const RoadSample at = c->road.sample({x, z});
            const Stake on = c->road.on_stake_line(at.station);
            const bool curved = c->settings.road.corner_radius > 0 || c->road.has_hills();
            // The game still supplies the height along the road, with its own blending.
            if (!game_height(sticks, surface, tuning, curved ? float(on.at.x) : x, curved ? float(on.at.z) : z, out))
                return false;
            double hill;
            if (c->road.hill_at(at.station, hill)) *out = float(hill);
            *out += float(c->road.cross_height(on, at.offset));
            return true;
        }
    } catch (...) {
    }
    return game_height(sticks, surface, tuning, x, z, out);
}

void* grid_hook(void* out, const SticksView* sticks, const Surface* surface, float spacing, float half_width, float fade) {
    std::vector<Stick> points;
    std::vector<int> order;
    try {
        reload_settings();  // the grid is laid again whenever a stick changes
        const Cached* c = road_for(group_of(sticks, surface), sticks, surface);
        if (c && c->settings.road.corner_radius > 0) {
            for (Vec2 p : c->road.outline(1.0)) {
                order.push_back(int(points.size()));
                points.push_back({float(p.x), float(p.z), 0, 0, 0, 0});
            }
        }
    } catch (...) {
        points.clear();
    }
    if (points.size() < 2) return game_grid(out, sticks, surface, spacing, half_width, fade);
    const SticksView curve{points.data(), points.size(), points.size()};
    Surface road{};
    road.order = order.data();
    road.order_count = road.order_capacity = order.size();
    return game_grid(out, &curve, &road, spacing, half_width, fade);
}

// True on the press, then repeatedly while the key stays down.
bool key_steps(controls::Control control, int side) {
    static uint64_t all_next[controls::Count][2];
    uint64_t& next = all_next[control][side];
    const uint64_t now = GetTickCount64();
    if (!controls::held(control, side)) return next = 0, false;
    if (next && now < next) return false;
    next = now + (next ? 90 : 400);
    return true;
}

// What the card was last built for. The card is built and drawn on the same thread, one after the other.
struct Shown { bool road = false; Slope slope; std::string lean; double ahead = 0, behind = 0; } shown;

std::string percent(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f%%", value + 0.0);
    return text;
}

void adjust_slope(uint8_t* card, uint8_t* site) {
    int group, id;
    std::memcpy(&group, site + kAdjustGroup, 4);
    std::memcpy(&id, site + kAdjustId, 4);
    if (!card[0] || group < 0 || group > 7) return;
    const auto& sticks = *(const SticksView*)(site + kGroups + 8 + group * kGroupSize);
    const auto& surface = *(const Surface*)(site + kSurfaces + group * sizeof(Surface));
    const std::vector<StickKey> road = road_keys(group, sticks, surface);
    int index = -1;
    for (size_t i = 0; i < road.size(); ++i)
        if (road[i].id == unsigned(id)) index = int(i);
    if (index < 0) return;

    std::vector<Slope> all = slopes.read(road, current_settings().slope);
    Slope& here = all[index];
    // Left and right are the player's: 1 when they look the way the road runs, else -1.
    float aim[3];
    std::memcpy(aim, site + kAim, sizeof aim);
    const int facing = dot({aim[0], aim[2]}, heading_at(road, index)) < 0 ? -1 : 1;

    using namespace controls;
    static int repeats;  // a held key goes faster after about a second
    const int way = int(key_steps(controls::Lean, 1)) - int(key_steps(controls::Lean, 0));
    if (!held(controls::Lean, 0) && !held(controls::Lean, 1)) repeats = 0;
    // Leaning right lowers the right side.
    const double turn = way * (way && ++repeats > 8 ? 2.0 : 0.5) * (here.crown ? 1 : -facing);
    const double ease = 10 * (int(key_steps(Smoothness, 1)) - int(key_steps(Smoothness, 0)));
    const double bend = 10 * (int(key_steps(Curve, 1)) - int(key_steps(Curve, 0)));
    static bool kind_was_held;
    const bool change_kind = held(LeanKind, 0) && !kind_was_held;
    kind_was_held = held(LeanKind, 0);
    if (turn != 0 || ease != 0 || bend != 0 || change_kind) {
        here.passing = false;
        here.percent = std::clamp(std::round(here.percent * 2 + turn * 2) / 2, -kMaxPercent, kMaxPercent);
        here.smooth = std::clamp(std::round(here.smooth / 10) * 10 + ease, 10.0, 100.0);
        // The curve keys work on the side of the stick the player faces.
        double& ahead = facing > 0 ? here.curve_after : here.curve_before;
        ahead = std::clamp(std::round(ahead / 10) * 10 + bend, -kMaxCurve, kMaxCurve);
        here.crown = here.crown != change_kind;
        if (change_kind) {  // a crown has no side, so keep the tilt's for the way back
            static bool leaned_left;
            if (here.crown) leaned_left = -facing * here.percent < 0;
            here.percent = std::abs(here.percent) * (here.crown ? 1 : leaned_left ? facing : -facing);
        }
        if (held(WholeRoad, 0)) {
            for (Slope& s : all) {  // the whole road, each stick keeping what was not changed
                if (turn != 0 || change_kind) s.crown = here.crown, s.percent = here.percent;
                if (ease != 0) s.smooth = here.smooth;
                if (bend != 0) s.curve_before = s.curve_after = facing > 0 ? here.curve_after : here.curve_before;
                s.passing = false;
            }
        }
        static bool warned;
        std::vector<Record> changed;
        const bool saved = slopes.write(road, all, &changed);
        sync::share(changed);
        if (!saved && !warned) {
            warned = true;
            ml->Log(kMod, "could not save the slopes; they last until the game closes");
        }
        version.fetch_add(1, std::memory_order_release);
        const int none = -1;  // what the game itself writes to have the grid laid again
        std::memcpy(site + kGridGroup, &none, 4);
    }
    const double lean = here.crown ? here.percent : -facing * here.percent;
    char text[48];
    std::snprintf(text, sizeof text, "%.1f%%%s", here.crown ? lean : std::abs(lean),
                  here.crown || lean == 0 ? "" : lean > 0 ? " right" : " left");
    const double ahead = facing > 0 ? here.curve_after : here.curve_before;
    const double behind = facing > 0 ? here.curve_before : here.curve_after;
    shown = {true, here, text, ahead, behind};
    if (show_keys) return;
    append(ml->game, *(GameString*)(card + kCardDetail),
           std::string("  ") + (here.crown ? "crown " : "tilt ") + text + "  smooth " + percent(here.smooth) + "  curve ahead " +
               percent(ahead) + "  behind " + percent(behind));
}


uint8_t* card_hook(uint8_t* card, uint8_t* site) {
    last_site = site;
    game_card(card, site);
    shown.road = false;
    try {
        if (active) adjust_slope(card, site);
    } catch (...) {
    }
    return card;
}

std::string metres(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f m", value);
    return text;
}

float hud_hook(uint8_t* site) {
    shown.road = false;
    const float top = game_hud(site);
    if (!active || !show_keys || !shown.road || !(top > 0)) return top;
    try {
        using namespace controls;
        const Slope& s = shown.slope;
        return draw_panel(ml->game, {{{key_text(controls::Lean, 0), key_text(controls::Lean, 1)}, s.crown ? "Crown" : "Tilt", shown.lean},
                                     {{key_text(LeanKind, 0), ""}, s.crown ? "Change to tilt" : "Change to crown", ""},
                                     {{key_text(Smoothness, 0), key_text(Smoothness, 1)}, "Slope smoothness", percent(s.smooth)},
                                     {{key_text(Curve, 0), key_text(Curve, 1)}, "Hill curve ahead", percent(shown.ahead)},
                                     {{"", ""}, "Hill curve behind", percent(shown.behind)},
                                     {{key_text(WholeRoad, 0), ""}, "Hold to change the whole road", ""},
                                     {{key_text(FastHeight, 0), ""}, "Hold with the scroll wheel: height step", metres(current_settings().fast_step)}},
                           top);
    } catch (...) {
        return top;
    }
}

// The scroll wheel's call: with the faster key held, each notch moves the height mark further. It goes
// through the game's own stick edit, so other players see it too.
void steps_hook(uint8_t* site, int steps) {
    try {
        if (active && controls::held(controls::FastHeight, 0)) {
            float step;
            std::memcpy(&step, site + kHeightStep, sizeof step);
            if (!(step > 0.001f && step < 1)) step = 0.02f;
            steps *= std::max(1, int(std::lround(current_settings().fast_step / step)));
        }
    } catch (...) {
    }
    game_steps(site, steps);
}

double number(const char* name, double fallback, double low, double high) {
    char text[64] = "";
    ml->Setting(kMod, name, text, sizeof text);
    char* end;
    const double v = std::strtod(text, &end);
    return end != text && std::isfinite(v) ? std::clamp(v, low, high) : fallback;
}

}  // namespace

void reload_settings() {
    Settings next;
    next.road.corner_radius = number("corner radius", 15, 0, 500);
    next.road.half_width = number("half width", 4, 0.5, 50);
    next.slope.percent = number("slope percent", 0, -kMaxPercent, kMaxPercent);
    next.slope.smooth = number("smoothness", 100, 10, 100);
    next.fast_step = number("fast height step", 0.2, 0.02, 5);
    char hints[8] = "";
    ml->Setting(kMod, "show keys", hints, sizeof hints);
    show_keys = _stricmp(hints, "off") != 0;
    char kind[16] = "";
    ml->Setting(kMod, "cross slope", kind, sizeof kind);
    next.slope.crown = !_stricmp(kind, "crown");
    std::lock_guard<std::mutex> hold(settings_lock);
    if (next == settings) return;
    settings = next;
    version.fetch_add(1, std::memory_order_release);
    ml->Log(kMod, "corner radius %.1f m, half width %.1f m, new roads %s %.1f%%, faster height %.2f m", next.road.corner_radius,
            next.road.half_width, next.slope.crown ? "crown" : "tilt", next.slope.percent, next.fast_step);
}

bool install(const MLApi* api, std::wstring slopes_file) {
    ml = api;
    if (api->version < 3 || !api->game_id || std::strcmp(api->game_id, kGameId)) {
        api->Log(kMod, "off: made for game build %s only", kGameId);
        return false;
    }
    bool ok = true;
    for (uint32_t call : kHeightCalls)
        ok = ok && api->HookCall(kMod, call, kHeight, (void*)&height_hook, (void**)&game_height);
    ok = ok && api->HookCall(kMod, kGridCall, kGrid, (void*)&grid_hook, (void**)&game_grid);
    ok = ok && api->HookCall(kMod, kCardCall, kCard, (void*)&card_hook, (void**)&game_card);
    ok = ok && api->HookCall(kMod, kHudCall, kHud, (void*)&hud_hook, (void**)&game_hud);
    ok = ok && api->HookCall(kMod, kWheelCall, kSteps, (void*)&steps_hook, (void**)&game_steps);
    ok = ok && controls::install(api);
    if (!ok) {
        api->Log(kMod, "off: a hook was refused, the game keeps its own grade sticks");
        return false;
    }
    slopes.open(std::move(slopes_file));
    const bool shared = sync::install(api->game, &slopes, [] {
        version.fetch_add(1, std::memory_order_release);
        if (uint8_t* site = last_site.load()) {
            const int none = -1;
            std::memcpy(site + kGridGroup, &none, 4);
        }
    }, [](const std::string& text) { ml->Log(kMod, "%s", text.c_str()); });
    api->Log(kMod, shared ? "slopes are shared with other players who have the mod"
                          : "slopes stay on this computer: Steam networking was not found");
    reload_settings();
    active = true;
    api->Log(kMod, "ready");
    return true;
}

}  // namespace stakes
