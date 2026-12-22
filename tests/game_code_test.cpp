// Runs the hooks against the real functions inside dirttown.exe, mapped but never started.
#include <string>
#include <atomic>
#include "../loader/call_hook.hpp"
#include "../src/game_string.hpp"
#include "../src/hooks.hpp"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace stakes;

struct Stick { float x, z, height, base; int steps; unsigned id; };
struct Sticks { Stick* data; size_t count, capacity; };
struct Surface { void* p[12]; int* order() { return (int*)p[9]; } size_t order_count() { return size_t(p[10]); } };
struct Lines { float (*points)[3]; size_t count, cap; int (*pairs)[2]; size_t pair_count, pair_cap; };

static uint8_t* game;
static int failures;
static void check(const char* what, bool ok, double got = 0) {
    failures += !ok;
    std::printf("%s %s (%.4f)\n", ok ? "ok  " : "FAIL", what, got);
}
static bool quiet;
static void Log(const char* mod, const char* fmt, ...) {
    if (quiet) return;
    va_list a; va_start(a, fmt); std::printf("     log %s: ", mod); std::vprintf(fmt, a); std::puts(""); va_end(a);
}
enum class CrossSlope { Flat, Crown, Tilt };
struct Wanted { double corner_radius; CrossSlope cross; double slope, half_width; };
static Wanted wanted;
static bool shift;
static const char* hints = "off";
static double fast_step = 0.2;  // the "fast height step" setting
static int Setting(const char*, const char* name, char* out, int n) {
    if (!std::strcmp(name, "show keys")) return std::snprintf(out, n, "%s", hints);
    if (!std::strcmp(name, "fast height step")) return std::snprintf(out, n, "%g", fast_step);
    if (!std::strcmp(name, "corner radius")) return std::snprintf(out, n, "%g", wanted.corner_radius);
    if (!std::strcmp(name, "slope percent")) return std::snprintf(out, n, "%g", wanted.cross == CrossSlope::Flat ? 0 : wanted.slope * 100);
    if (!std::strcmp(name, "half width")) return std::snprintf(out, n, "%g", wanted.half_width);
    return std::snprintf(out, n, "%s", wanted.cross == CrossSlope::Crown ? "crown" : wanted.cross == CrossSlope::Tilt ? "tilt" : "off");
}
using String = GameString;
// Stands in for the game's card, which needs a whole site around it.
static uint8_t* fake_card(uint8_t* card, uint8_t*) {
    card[0] = 1;
    auto* s = (String*)(card + 0x48);
    s->data = s->local;
    s->size = 10;
    std::memcpy(s->local, "cut 0.30 m", 11);
    return card;
}
static uint8_t* build_card(uint8_t* site) {
    static uint8_t c[0x100];
    const uint8_t* call = game + 0x12c1968;
    int32_t off; std::memcpy(&off, call + 1, 4);
    return ((uint8_t* (*)(uint8_t*, uint8_t*))(call + 5 + off))(c, site);
}
static float fake_hud(uint8_t* site) { build_card(site); return 880; }
static float no_axis(void*, int, int, const void*) { return 0; }
static std::vector<int> moved;  // what the scroll wheel asked the game to move the height mark by
static void fake_steps(uint8_t*, int steps) { moved.push_back(steps); }
static uint8_t* bindings_table[0x40];  // the game's bindings: entries first, then per-row flags at 0x60
static uint8_t keyboard[512];
static struct { const uint8_t* keys; uint64_t unused; uint32_t mouse; } input = {keyboard, 0, 0};
// Reads the keys through the game's own hooked call.
static void poll() {
    const uint8_t* call = game + 0x97ad6d;
    int32_t off; std::memcpy(&off, call + 1, 4);
    ((float (*)(void*, int, int, const void*))(call + 5 + off))(bindings_table, 0x19, 0, &input);
}
static void press(const char* key) {
    static const struct { const char* name; int code; } codes[] = {
        {"slope up", 48}, {"slope down", 47}, {"tilt or crown", 49}, {"smoother", 55}, {"sharper", 54}, {"more curve", 75}, {"less curve", 78}, {"fast height", 224}};
    std::memset(keyboard, 0, sizeof keyboard);
    for (auto& c : codes) if (!std::strcmp(c.name, key)) keyboard[c.code] = 1;
    keyboard[225] = shift;
    poll();
}
static int HookCall(const char*, uint32_t s, uint32_t t, void* f, void** o) {
    const bool ok = hook_call(game, s, t, f, o);
    if (ok && t == 0x10b90) *o = (void*)&no_axis;
    if (ok && t == 0x11c62f0) *o = (void*)&fake_steps;
    if (ok && t == 0x12c18f0) *o = (void*)&fake_hud;
    if (ok && t == 0x12bf690) *o = (void*)&fake_card;
    return ok;
}

static bool map_game(const char* path) {
    std::string steam(path);  // the game's own Steam DLL, so its imports resolve as in the game
    steam.erase(steam.find_last_of("\\/") + 1);
    LoadLibraryExA((steam + "steam_api64.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    game = (uint8_t*)LoadLibraryExA(path, nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!game) return false;
    auto* nt = (IMAGE_NT_HEADERS64*)(game + ((IMAGE_DOS_HEADER*)game)->e_lfanew);
    auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(game + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; d->Name; ++d) {
        HMODULE dll = GetModuleHandleA((char*)game + d->Name);
        if (!dll) dll = LoadLibraryExA((char*)game + d->Name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) continue;
        auto* names = (uint64_t*)(game + d->OriginalFirstThunk);
        auto* slots = (uint64_t*)(game + d->FirstThunk);
        DWORD old;
        for (; *names; ++names, ++slots) {
            if (*names >> 63) continue;
            VirtualProtect(slots, 8, PAGE_READWRITE, &old);
            *slots = (uint64_t)GetProcAddress(dll, (char*)game + *names + 2);
        }
    }
    return true;
}

using BuildFn = void* (*)(Surface*, const Sticks*, uint8_t mode);
using EvalFn = bool (*)(const Sticks*, const Surface*, const void*, float, float, float*, float*, float*);

static Surface build(Sticks& s, uint8_t mode) { Surface d{}; ((BuildFn)(game + 0x588810))(&d, &s, mode); return d; }
static float tuning[16] = {0.02f, 0, 0, 0, 0, 0, 0, 1, 4};
static float height(Sticks& s, Surface& d, float x, float z, float* dx = nullptr, float* dz = nullptr) {
    float h = NAN;
    ((EvalFn)(game + 0x58b540))(&s, &d, tuning, x, z, &h, dx, dz);
    return h;
}
// Calls the grid layout through its hooked call instruction, as the game does.
static Lines grid(Sticks& s, Surface& d) {
    const uint8_t* site = game + 0x11ca76b;
    int32_t off; std::memcpy(&off, site + 1, 4);
    Lines out{};
    ((void* (*)(void*, const Sticks*, const Surface*, float, float, float))(site + 5 + off))(&out, &s, &d, 2, 4, 3);
    return out;
}
static void use(Wanted s) { wanted = s; reload_settings(); }

// Registers the controls through the game's own hooked call and reads the default keys with its own parser.
static void controls_test() {
    DWORD old;
    VirtualProtect(game + 0x2090000, 0x1000, PAGE_READWRITE, &old);
    struct { void* data; size_t count, capacity; } items{};
    const uint8_t* call = game + 0x94ea1d;
    int32_t off; std::memcpy(&off, call + 1, 4);
    const auto list = (void (*)(void*))(call + 5 + off);
    for (int again = 0; again < 3; ++again) {
        items = {};
        list(&items);  // the game lists them again whenever its mods change
    }
    uint8_t* registry = ((uint8_t* (*)())(game + 0x9ad0))();
    const size_t rows = *(size_t*)(registry + 8);
    uint8_t* row = *(uint8_t**)registry;
    check("the game lists six more controls", rows == 104 + 6, double(rows));
    check("under one item", *(size_t*)(registry + 0x20) == 1);
    std::printf("     item \"%s\" / \"%s\"\n", (*(String**)(registry + 0x18))[0].data, (*(String**)(registry + 0x18))[1].data);
    for (size_t i = 104; i < rows; ++i)
        check("listed under ON FOOT", !std::strcmp(*(char**)(row + i * 0x70 + 0x20), "ON FOOT"));
    static uint8_t entries[128 * 0x120], flags[128 * 3];
    bindings_table[0] = entries;
    *(uint8_t**)((uint8_t*)bindings_table + 0x60) = flags;
    for (size_t i = 104; i < rows; ++i) {
        uint8_t* control = (*(uint8_t***)(registry + 0x80))[i];
        const auto* keys = *(String**)(control + 0x88);
        const size_t count = *(size_t*)(control + 0x90);
        for (size_t k = 0; k < count; ++k) {
            const struct { size_t n; const char* p; } view{keys[k].size, keys[k].data};
            const bool read = ((bool (*)(int, int, const void*, int, void*))(game + 0x6ff0))(0, row[i * 0x70 + 8], &view, int(k), entries + i * 0x120);
            std::printf("%s the game reads \"%s\" for %s (%s; ends \"%s\", \"%s\")\n", read ? "ok  " : "FAIL", keys[k].data, *(char**)(row + i * 0x70),
                        *(char**)(row + i * 0x70 + 0x10), ((String*)(control + 0x40))->data, ((String*)(control + 0x60))->data);
            failures += !read;
        }
    }
}

// Draws the key panel in a real frame of the game's own Dear ImGui and saves it as a picture.
static void panel_test(uint8_t* site, const char* file) {
    DWORD old;
    VirtualProtect(game + 0x2095000, 0x3000, PAGE_READWRITE, &old);
    game[0x2095f58] = 1;                        // the game's settings count as read
    *(int*)(game + 0x2095f60 + 0x34) = 100;     // HUD scale
    void* context = ((void* (*)(void*))(game + 0x18960c0))(nullptr);
    uint8_t* io = ((uint8_t* (*)())(game + 0x18403e0))();
    check("the game's ImGui starts", context != nullptr);
    *(int*)(io + 4) |= 1 << 4;                  // the renderer takes textures
    const float screen[2] = {1920, 1080};
    std::memcpy(io + 8, screen, 8);
    *(const char**)(io + 0x20) = nullptr;       // writes no imgui.ini
    ((void (*)())(game + 0x1884ed0))();         // NewFrame
    press("");
    hints = "on";
    reload_settings();
    const uint8_t* call = game + 0x97af08;
    int32_t off; std::memcpy(&off, call + 1, 4);
    const auto hud = (float (*)(uint8_t*))(call + 5 + off);
    const float top = hud(site);
    check("panel sits above the card", top > 600 && top < 870, top);
    *(int*)(site + 0x1b24) = -1;
    check("no stick being adjusted: no panel", hud(site) == 880);
    *(int*)(site + 0x1b24) = 3;

    ((bool (*)(const char*, bool*, int))(game + 0x186ae10))("Road stakes keys", nullptr, 0x312ab);
    uint8_t* list = ((uint8_t* (*)())(game + 0x1844050))();
    ((void (*)())(game + 0x1877730))();
    struct Vertex { float x, y, u, v; uint32_t colour; };
    const int indices = *(int*)(list + 0x10), vertices = *(int*)(list + 0x20);
    const auto* index = *(const uint16_t**)(list + 0x18);
    const auto* vertex = *(const Vertex**)(list + 0x28);
    std::printf("     panel: %d vertices, %d indices\n", vertices, indices);
    check("panel has text and boxes", vertices > 300 && indices > 500, vertices);
    // The font picture: the first thing in the atlas that looks like a texture of 4 bytes a pixel.
    uint8_t* atlas = *(uint8_t**)(io + 0x38);
    const uint8_t* pixels = nullptr; int tw = 0, th = 0;
    for (int i = 0; i < 0x90 && !pixels; i += 8) {
        const int* t = *(const int**)(atlas + i);
        if (uintptr_t(t) < 0x10000 || IsBadReadPtr(t, 0x60)) continue;
        for (int j = 2; j < 14 && !pixels; ++j) {
            if (t[j] < 64 || t[j] > 8192 || t[j + 1] < 16 || t[j + 1] > 8192 || (t[j + 2] != 4 && t[j + 2] != 1)) continue;
            for (int k = (j + 4) & ~1; k < (j + 8); k += 2) {
                const auto* p = *(const uint8_t* const*)(t + k);
                if (uintptr_t(p) > 0x10000 && !IsBadReadPtr(p, size_t(t[j]) * t[j + 1] * t[j + 2]) && t[j + 2] == 4) { pixels = p; tw = t[j]; th = t[j + 1]; break; }
            }
        }
    }
    std::printf("     font picture %d x %d\n", tw, th);
    if (!file || !pixels || index == nullptr) return;
    const int W = 1920, H = 1080;
    std::vector<float> image(W * H * 3, 0.45f);
    for (int i = 0; i + 2 < indices; i += 3) {
        const Vertex &a = vertex[index[i]], &b = vertex[index[i + 1]], &c = vertex[index[i + 2]];
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (area == 0) continue;
        for (int y = std::max(0, int(std::min({a.y, b.y, c.y}))); y <= std::min(H - 1, int(std::max({a.y, b.y, c.y}))); ++y)
            for (int x = std::max(0, int(std::min({a.x, b.x, c.x}))); x <= std::min(W - 1, int(std::max({a.x, b.x, c.x}))); ++x) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float u = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
                const float v = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area, w = 1 - u - v;
                if (u < 0 || v < 0 || w < 0) continue;
                const int tx = std::clamp(int((a.u * u + b.u * v + c.u * w) * tw), 0, tw - 1), ty = std::clamp(int((a.v * u + b.v * v + c.v * w) * th), 0, th - 1);
                const float alpha = pixels[(ty * tw + tx) * 4 + 3] / 255.f * ((a.colour >> 24) * u + (b.colour >> 24) * v + (c.colour >> 24) * w) / 255.f;
                for (int k = 0; k < 3; ++k) {
                    float& out = image[(y * W + x) * 3 + k];
                    out += (((a.colour >> (8 * k)) & 255) / 255.f - out) * alpha;
                }
            }
    }
    FILE* f = std::fopen(file, "wb");
    const int x0 = 660, x1 = 1260, y0 = int(top) - 20, y1 = 900;
    std::fprintf(f, "P6 %d %d 255\n", x1 - x0, y1 - y0);
    for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) for (int k = 0; k < 3; ++k) std::fputc(int(image[(y * W + x) * 3 + k] * 255), f);
    std::fclose(f);
}

static LONG CALLBACK where_it_crashed(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    std::printf("CRASH at +0x%llx touching %llx, called from", (unsigned long long)(e->ContextRecord->Rip - (uint64_t)game), (unsigned long long)e->ExceptionRecord->ExceptionInformation[1]);
    const auto* stack = (const uint64_t*)e->ContextRecord->Rsp;
    for (int i = 0, n = 0; i < 200 && n < 8; ++i)
        if (stack[i] - (uint64_t)game < 0x1d16000) std::printf(" +0x%llx", (unsigned long long)(stack[i] - (uint64_t)game)), ++n;
    std::puts("");
    return EXCEPTION_CONTINUE_SEARCH;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    AddVectoredExceptionHandler(1, where_it_crashed);
    if (argc < 2 || !map_game(argv[1])) return std::puts("could not map the game"), 2;

    // Lay the group out as it is inside the game's site: sticks and surface at their own offsets.
    static uint8_t site[0x25000];
    const int group = 3;
    Stick bend[] = {{0, 0, 10, 10, 0, 1}, {40, 0, 12, 12, 0, 2}, {40, 40, 11, 11, 0, 3}};
    Sticks& sticks = *(Sticks*)(site + 0x1658 + group * 0x20);
    Surface& road = *(Surface*)(site + 0x1750 + group * 0x60);
    sticks = {bend, 3, 3};
    Surface pad{};
    int road_mode = -1;
    for (int mode = 0; mode < 2; ++mode) {
        Surface d = build(sticks, uint8_t(mode));
        std::printf("     mode %d: %zu areas, %zu in road order\n", mode, size_t(d.p[1]), d.order_count());
        if (d.order_count()) road = d, road_mode = mode; else pad = d;
    }
    check("the game orders these sticks as a road", road_mode >= 0, road_mode);
    if (road_mode < 0) return 1;

    float plain[41][41], pad_plain[41][41];
    for (int i = 0; i < 41; ++i) for (int j = 0; j < 41; ++j) {
        plain[i][j] = height(sticks, road, i * 1.5f - 5, j * 1.5f - 10);
        pad_plain[i][j] = height(sticks, pad, i * 1.5f - 5, j * 1.5f - 10);
    }
    // How far the untouched game strays from a plain ramp between two sticks.
    double own = 0, own_at = 0;
    for (double x = 0; x <= 40; x += 0.05) {
        const double e = std::abs(height(sticks, road, float(x), 0) - (10 + x / 20));
        if (e > own) own = e, own_at = x;
    }
    std::printf("     untouched game: up to %.4f m off a plain ramp, at %.2f m of 40\n", own, own_at);
    const Lines before = grid(sticks, road);
    std::printf("     game's own grid: %zu points, %zu lines\n", before.count, before.pair_count);

    MLApi api{};
    api.version = 5; api.game = game; api.Log = Log; api.Setting = Setting; api.HookCall = HookCall;
    api.game_id = "000000000000";
    check("another game build: stays off", !install(&api, L"build\\test_slopes.txt"));
    api.game_id = kGameId;
    wanted = {0, CrossSlope::Flat, 0, 4};
    DeleteFileW(L"build\\test_slopes.txt");
    check("hooks go in", install(&api, L"build\\test_slopes.txt"));
    {
        HMODULE self = GetModuleHandleA(nullptr);
        auto* nt = (IMAGE_NT_HEADERS64*)(game + ((IMAGE_DOS_HEADER*)game)->e_lfanew);
        auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(game + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
        int ours = 0;
        for (; d->Name; ++d) {
            if (_stricmp((char*)game + d->Name, "steam_api64.dll")) continue;
            auto* names = (uint64_t*)(game + d->OriginalFirstThunk);
            auto* slots = (uint64_t*)(game + d->FirstThunk);
            for (; *names; ++names, ++slots) {
                MEMORY_BASIC_INFORMATION m{};
                VirtualQuery((void*)*slots, &m, sizeof m);
                ours += m.AllocationBase == self;  // now points into the mod, here built into this test
            }
        }
        check("four of the game's Steam calls now go through the mod", ours == 4, ours);
    }
    void* orig;
    check("a wrong address is refused", !hook_call(game, 0x58b578, 0x5861d0, (void*)&main, &orig));

    auto differs = [&](Surface& d, float (*want)[41]) {
        double worst = 0;
        for (int i = 0; i < 41; ++i) for (int j = 0; j < 41; ++j) {
            const double e = std::abs(height(sticks, d, i * 1.5f - 5, j * 1.5f - 10) - want[i][j]);
            worst = std::isfinite(e) ? std::max(worst, e) : 1e9;
        }
        return worst;
    };
    check("features off: ROAD is the game's own", differs(road, plain) == 0, differs(road, plain));

    use({15, CrossSlope::Tilt, 0.04, 4});
    check("features on: PAD is untouched", differs(pad, pad_plain) == 0, differs(pad, pad_plain));

    quiet = true;
    const RoadProfile want({{{bend[0].x, bend[0].z}, 10}, {{40, 0}, 12}, {{40, 40}, 11}}, RoadSettings{15, 4});
    double worst = 0, slope_worst = 0;
    const bool forward = bend[road.order()[0]].id == 1;
    for (double s = 1; s < want.total_length() - 1; s += 0.5) for (double o : {-3.0, 0.0, 3.0}) {
        const Vec2 a = want.point(s), t = want.point(s + 0.01) - a, n = Vec2{-t.z, t.x} * (1 / length(t)), q = a + n * o;
        const RoadSample r = want.sample(q);
        const Stake on = want.on_stake_line(r.station);
        use({0, CrossSlope::Flat, 0, 4});
        const double h = height(sticks, road, float(on.at.x), float(on.at.z)) + (forward ? 1 : -1) * 0.04 * r.offset;
        use({15, CrossSlope::Tilt, 0.04, 4});
        float dx = 0, dz = 0;
        worst = std::max(worst, std::abs(height(sticks, road, float(q.x), float(q.z), &dx, &dz) - h));
        slope_worst = std::max(slope_worst, std::abs(std::abs(dx * n.x + dz * n.z) - 0.04));
    }
    check("curve and tilt: worst error against the game's own ramp", worst < 0.001, worst);
    check("curve and tilt: worst cross slope error", slope_worst < 0.01, slope_worst);

    const Lines after = grid(sticks, road);
    double off_curve = 0, off_kink = 1e9; bool finite = true;
    for (size_t i = 0; i < after.count; ++i) {
        const Vec2 p{after.points[i][0], after.points[i][1]};
        finite = finite && std::isfinite(p.x) && std::isfinite(p.z);
        off_kink = std::min(off_kink, length(p - Vec2{40, 0}));
        off_curve = std::max(off_curve, std::abs(want.sample(p).offset));
    }
    std::printf("     curved grid: %zu points, %zu lines\n", after.count, after.pair_count);
    check("grid: all points are numbers", finite && after.count > 0);
    check("grid: stays within the road's width", off_curve < 4.3, off_curve);

    check("grid: the curve goes through the corner stake", off_kink < 0.6, off_kink);
    check("height at the corner stake is the stake's", std::abs(height(sticks, road, 40, 0) - 12) < 0.001, height(sticks, road, 40, 0));

    FILE* svg = argc > 2 ? std::fopen(argv[2], "w") : nullptr;
    if (svg) {
        std::fprintf(svg, "<svg xmlns='http://www.w3.org/2000/svg' viewBox='-8 -8 120 56' width='1200' height='560'><rect x='-8' y='-8' width='120' height='56' fill='#fff'/>");
        const Lines* both[] = {&before, &after};
        for (int k = 0; k < 2; ++k) {
            for (size_t i = 0; i < both[k]->pair_count; ++i) {
                const float* a = both[k]->points[both[k]->pairs[i][0]]; const float* b = both[k]->points[both[k]->pairs[i][1]];
                std::fprintf(svg, "<path d='M%f %fL%f %f' stroke='#246' stroke-width='.15'/>", a[0] + k * 55, a[1], b[0] + k * 55, b[1]);
            }
            for (const Stick& s : bend) std::fprintf(svg, "<circle cx='%f' cy='%f' r='.7' fill='#d22'/>", s.x + k * 55, s.z);
        }
        std::fprintf(svg, "</svg>"); std::fclose(svg);
    }

    use({15, CrossSlope::Crown, 0.03, 4});
    check("crown: edge is lower than the centre", std::abs(height(sticks, road, 12, 3) - height(sticks, road, 12, 0) + 0.09) < 0.01,
          height(sticks, road, 12, 3) - height(sticks, road, 12, 0));

    // The card and its keys, through the game's own hooked call.
    use({15, CrossSlope::Flat, 0, 4});
    auto card = [&](const char* key) {
        press("");
        build_card(site);
        press(key);
        uint8_t* c = build_card(site);
        press("");
        return std::string(((String*)(c + 0x48))->data, ((String*)(c + 0x48))->size);
    };
    auto shows = [&](const char* what, const std::string& got, const char* want_text) {
        failures += got != want_text;
        std::printf("%s %s: \"%s\"\n", got == want_text ? "ok  " : "FAIL", what, got.c_str());
    };
    // Against the same points before any slope, so the road's own climb drops out.
    const float flat_side = height(sticks, road, 8, 2), flat_mid = height(sticks, road, 8, 0);
    auto lean = [&] { return (height(sticks, road, 8, 2) - flat_side) - (height(sticks, road, 8, 0) - flat_mid); };
    controls_test();
    // The scroll wheel, through the game's own hooked call.
    {
        const uint8_t* call = game + 0x970d91;
        int32_t off; std::memcpy(&off, call + 1, 4);
        const auto wheel = (void (*)(uint8_t*, int))(call + 5 + off);
        const float step = 0.02f;
        std::memcpy(site + 0x1a7c, &step, 4);
        press("");
        wheel(site, 3);
        check("the wheel alone keeps the game's steps", moved.back() == 3, moved.back());
        press("fast height");
        wheel(site, 2);
        check("with Ctrl, 2 notches move 0.4 m", moved.back() == 20, moved.back());
        wheel(site, -1);
        check("with Ctrl, down works too", moved.back() == -10, moved.back());
        fast_step = 0.5;
        reload_settings();
        wheel(site, 1);
        check("a 0.5 m step from the settings", moved.back() == 25, moved.back());
        fast_step = 0.2;
        reload_settings();
        press("");
        wheel(site, 1);
        check("letting go of Ctrl goes back to the game's step", moved.back() == 1, moved.back());
    }
    const float along[3] = {1, 0, 1}, back[3] = {-1, 0, -1};
    const bool runs_forward = bend[road.order()[0]].id == 1;
    std::memcpy(site + 0x24a00, runs_forward ? along : back, 12);
    auto turn_and_card = [&] {
        float* aim = (float*)(site + 0x24a00);
        for (int k = 0; k < 3; k += 2) aim[k] = -aim[k];
        return card("");
    };
    *(int*)(site + 0x1b24) = -1;
    *(int*)(site + 0x1b28) = 2;
    shows("no stick being adjusted: card untouched", card("slope up"), "cut 0.30 m");
    *(int*)(site + 0x1b24) = group;
    shows("card shows the slope", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 0%  behind 0%");
    *(int*)(site + 0x16e1c) = group;
    // A road nobody has touched: one stick must not take the others with it.
    const float z0 = height(sticks, road, 0, 2), z1 = height(sticks, road, 40, 40);
    for (int i = 0; i < 8; ++i) card("slope up");
    shows("fresh road: the stick has its slope", card(""), "cut 0.30 m  tilt 4.0% right  smooth 100%  curve ahead 0%  behind 0%");
    *(int*)(site + 0x1b28) = 1;
    shows("fresh road: the next stick stays level", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 0%  behind 0%");
    check("fresh road: both ends stay as they were", std::abs(height(sticks, road, 0, 2) - z0) < 0.002 && std::abs(height(sticks, road, 40, 40) - z1) < 0.002,
          height(sticks, road, 0, 2) - z0);
    *(int*)(site + 0x1b28) = 2;
    shows("sharper", card("sharper"), "cut 0.30 m  tilt 4.0% right  smooth 90%  curve ahead 0%  behind 0%");
    for (int i = 0; i < 12; ++i) card("sharper");
    shows("sharper stops at 10 %", card(""), "cut 0.30 m  tilt 4.0% right  smooth 10%  curve ahead 0%  behind 0%");
    for (int i = 0; i < 12; ++i) card("smoother");
    shift = true;
    for (int i = 0; i < 8; ++i) card("slope down");
    *(int*)(site + 0x1b28) = 1;
    shows("with Shift the whole road follows", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 0%  behind 0%");
    *(int*)(site + 0x1b28) = 2;
    // Hills, on the same road: the middle stick is its highest.
    const float quarter = height(sticks, road, 20, 0);
    shift = false;
    for (int i = 0; i < 10; ++i) card("more curve");
    shows("curve at one stick", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 100%  behind 0%");
    check("curved: the stick's own height holds", std::abs(height(sticks, road, 40, 0) - 12) < 0.001, height(sticks, road, 40, 0));
    float over_x = 0, over_z = 0;
    shows("turned round, it is behind", turn_and_card(), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 0%  behind 100%");
    for (int i = 0; i < 10; ++i) card("more curve");
    turn_and_card();
    shows("both sides curved", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 100%  behind 100%");
    height(sticks, road, 40, 0, &over_x, &over_z);
    check("curved: level over the top", std::abs(over_x) + std::abs(over_z) < 0.01, over_x);
    check("curved: the way up is reshaped", std::abs(height(sticks, road, 20, 0) - quarter) > 0.02, height(sticks, road, 20, 0) - quarter);
    *(int*)(site + 0x1b28) = 1;
    shows("curve stays with its own stick", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 0%  behind 0%");
    *(int*)(site + 0x1b28) = 2;
    for (int i = 0; i < 10; ++i) card("less curve");
    turn_and_card();
    for (int i = 0; i < 10; ++i) card("less curve");
    turn_and_card();
    check("back to 0: exactly the game's heights again", height(sticks, road, 20, 0) == quarter, height(sticks, road, 20, 0) - quarter);
    for (int i = 0; i < 25; ++i) card("less curve");
    shows("negative stops at -200", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead -200%  behind 0%");
    turn_and_card();
    for (int i = 0; i < 25; ++i) card("less curve");
    shows("both sides at -200", turn_and_card(), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead -200%  behind -200%");
    check("negative: the stick's own height holds", std::abs(height(sticks, road, 40, 0) - 12) < 0.001, height(sticks, road, 40, 0));
    check("negative: lower than the plain climb half way up", height(sticks, road, 20, 0) < quarter - 0.2f, height(sticks, road, 20, 0) - quarter);
    for (int i = 0; i < 45; ++i) card("more curve");
    shows("positive stops at 200", card(""), "cut 0.30 m  tilt 0.0%  smooth 100%  curve ahead 200%  behind -200%");
    for (int i = 0; i < 20; ++i) card("less curve");
    turn_and_card();
    for (int i = 0; i < 20; ++i) card("more curve");
    turn_and_card();
    shift = true;
    *(int*)(site + 0x16e1c) = group;
    shows("key raises it", card("slope up"), "cut 0.30 m  tilt 0.5% right  smooth 100%  curve ahead 0%  behind 0%");
    check("the grid is told to redraw", *(int*)(site + 0x16e1c) == -1);
    card("slope up"), card("slope up"), card("slope up");
    const double leaning = lean();
    // Looking along +x +z, the player's right is +z here, and ] must lower that side.
    check("] leans to the player's right", (runs_forward ? leaning : -leaning) < 0, leaning);
    std::memcpy(site + 0x24a00, runs_forward ? back : along, 12);
    shows("turned round, the same road reads left", card(""), "cut 0.30 m  tilt 2.0% left  smooth 100%  curve ahead 0%  behind 0%");
    const double before_turn = lean();
    card("slope up");
    check("turned round, ] still leans to the player's right", (lean() - before_turn) * before_turn < 0, lean() - before_turn);
    card("slope down");
    std::memcpy(site + 0x24a00, runs_forward ? along : back, 12);
    check("the whole road leans", std::abs(std::abs(leaning) - 0.0395) < 0.001, leaning);
    std::swap(road.order()[0], road.order()[2]);
    check("the game reversing the road keeps the same side up", std::abs(lean() - leaning) < 0.002, lean());
    std::swap(road.order()[0], road.order()[2]);
    shows("switch to crown", card("tilt or crown"), "cut 0.30 m  crown 2.0%  smooth 100%  curve ahead 0%  behind 0%");
    shows("and back", card("tilt or crown"), "cut 0.30 m  tilt 2.0% right  smooth 100%  curve ahead 0%  behind 0%");
    for (int i = 0; i < 250; ++i) card("slope down");
    shows("stops at the limit", card(""), "cut 0.30 m  tilt 100.0% left  smooth 100%  curve ahead 0%  behind 0%");
    for (int i = 0; i < 206; ++i) card("slope up");
    check("full slope still gives real heights", std::isfinite(height(sticks, road, 8, 2)));
    shows("ready to reload", card(""), "cut 0.30 m  tilt 3.0% right  smooth 100%  curve ahead 0%  behind 0%");
    const Stick extra = {0, 0, 10, 10, 0, 9};
    const Stick was = bend[0];
    bend[0] = {-5, 0, 10, 10, 0, extra.id};
    *(int*)(site + 0x1b28) = 9;
    shows("a new stick takes the road's slope", card(""), "cut 0.30 m  tilt 3.0% right  smooth 100%  curve ahead 0%  behind 0%");
    bend[0] = was;
    *(int*)(site + 0x1b28) = 2;
    {
        SlopeBook saved;
        saved.open(L"build\\test_slopes.txt");
        std::vector<StickKey> keys;
        for (int i = 0; i < 3; ++i) keys.push_back({group, bend[i].id, bend[i].x, bend[i].z});
        const auto loaded = saved.read(keys, {});
        check("slopes come back from the file", std::abs(loaded[0].percent) == 3 && loaded[0] == loaded[2], loaded[0].percent);
        FILE* old = std::fopen("build\\test_slopes.txt", "w");
        std::fprintf(old, "%d %u %a %a 1.0 0.0 crown 2.500\n", group, bend[0].id, bend[0].x, bend[0].z);
        std::fclose(old);
        saved.open(L"build\\test_slopes.txt");
        check("a version 0.2 file still loads", saved.read(keys, {})[0] == Slope{true, 2.5, 100}, saved.read(keys, {})[0].percent);
        old = std::fopen("build\\test_slopes.txt", "w");
        std::fprintf(old, "%d %u %a %a 1.0 0.0 tilt 2.500 40\n", group, bend[0].id, bend[0].x, bend[0].z);
        std::fclose(old);
        saved.open(L"build\\test_slopes.txt");
        check("a version 0.3 file still loads", saved.read(keys, {})[0] == Slope{false, 2.5, 40, 0, 0}, saved.read(keys, {})[0].smooth);
        old = std::fopen("build\\test_slopes.txt", "w");
        std::fprintf(old, "%d %u %a %a 1.0 0.0 tilt 2.500 40 -150\n", group, bend[0].id, bend[0].x, bend[0].z);
        std::fclose(old);
        saved.open(L"build\\test_slopes.txt");
        const Slope six = saved.read(keys, {})[0];
        check("a version 0.6 file gives both sides its curve", saved.read(keys, {})[0] == Slope{false, 2.5, 40, -150, -150});
        keys[0].x += 1;
        check("another site's stick is not mixed up", saved.read({keys[0], {group, 77, 5, 5}}, {}) == std::vector<Slope>(2));
    }

    panel_test(site, argc > 3 ? argv[3] : nullptr);

    std::atomic<int> bad{0};
    auto hammer = [&] { for (int i = 0; i < 100000; ++i) if (!std::isfinite(height(sticks, road, float(i % 45), float(i % 37)))) ++bad; };
    std::thread a(hammer), b(hammer);
    for (int i = 0; i < 200; ++i) use({double(i % 20), CrossSlope::Tilt, 0.04, 4});
    a.join(); b.join();
    check("two threads while settings change", bad == 0, bad);

    Stick many[256];
    for (int i = 0; i < 256; ++i) many[i] = {i * 6.f, 20 * std::sin(i * 0.4f), 5, 5, 0, unsigned(i + 1)};
    Sticks full{many, 256, 256};
    Surface d = build(full, uint8_t(road_mode));
    use({15, CrossSlope::Tilt, 0.04, 4});
    LARGE_INTEGER f, t0, t1, t2; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    for (int i = 0; i < 1000; ++i) height(full, d, float(i), 3);
    QueryPerformanceCounter(&t1); grid(full, d); QueryPerformanceCounter(&t2);
    const double us = 1e6 * (t1.QuadPart - t0.QuadPart) / f.QuadPart / 1000, ms = 1e3 * (t2.QuadPart - t1.QuadPart) / f.QuadPart;
    check("full group of 256: microseconds per height", us < 100, us);
    check("full group of 256: milliseconds per grid", ms < 200, ms);

    std::printf("%d failure(s)\n", failures);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), failures != 0);
}
