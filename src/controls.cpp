#include "controls.hpp"
#include "game_string.hpp"
#include "hooks.hpp"

namespace stakes::controls {
namespace {

template <class T> struct GameVector { T* data; size_t count, capacity; };

// What the game builds from a mod's [[control]] rows before listing them.
struct GameControl {
    GameString name, label, ends[2];  // the ends in the order of the keys
    uint8_t one_way, action, pad0[6];
    GameVector<GameString> keys, pads, sticks;
    uint8_t press, toggle, pad1[6];
    GameString same_as;
};
static_assert(sizeof(GameControl) == 0xf8);
struct GameItem {
    GameString id, title;
    GameVector<GameControl> controls;
    uint8_t traits[0x10];
    GameString path;  // the game fills it in
};
static_assert(sizeof(GameItem) == 0x88);

// One bound key. A control has four for the keyboard: two choices for each of its two ends.
struct Binding {
    uint8_t kind;  // 0 none, 1 a key, 2 a mouse button
    uint8_t pad0;
    uint16_t code;
    uint8_t pad1[2];
    uint8_t with;  // a second key held with it
    uint8_t pad2[0x11];
};
static_assert(sizeof(Binding) == 0x18);
struct Input {
    const uint8_t* keys;  // by SDL scancode
    uint64_t unused;
    uint32_t mouse;       // bit 0 the left button
};

using ListFn = void (*)(GameVector<GameItem>*);
using AxisFn = float (*)(void* bindings, int action, int device, const Input*);

constexpr uint32_t kList = 0x350a0, kListCall = 0x94ea1d;
constexpr uint32_t kAxis = 0x10b90, kHeightKeyCall = 0x97ad6d;  // reads the stick height keys every frame
constexpr uint32_t kRegistry = 0x9ad0, kFindRow = 0xa370, kBindings = 0xb2a0, kWithHeld = 0x15b0, kName = 0x6420;

struct Row {
    const char *name, *label, *ends[2];
    bool one_way, press;
    const char* keys[2];
};
constexpr Row kRows[Count] = {
    {"slope", "Road slope", {"lean left", "lean right"}, false, false, {"[ / ]", nullptr}},
    {"slope_type", "Tilt or crown", {nullptr, nullptr}, true, true, {"\\", nullptr}},
    {"smoothness", "Slope smoothness", {"sharper", "smoother"}, false, false, {", / .", nullptr}},
    {"curve", "Hill curve ahead", {"less", "more"}, false, false, {"PageDown / PageUp", nullptr}},
    {"whole_road", "Change the whole road", {nullptr, nullptr}, true, false, {"Left Shift", "Right Shift"}},
    {"fast_height", "Faster height (with the scroll wheel)", {nullptr, nullptr}, true, false, {"Left Ctrl", "Right Ctrl"}},
};

uint8_t* game;
ListFn game_list;
AxisFn game_axis;
int rows[Count] = {-1, -1, -1, -1, -1};
void* bindings;
bool down[Count][2];
uint64_t read_at;

const Binding* binding(int control, int side) {
    if (!bindings || rows[control] < 0) return nullptr;
    const auto* all = ((const Binding* (*)(void*, size_t, int, int))(game + kBindings))(bindings, size_t(rows[control]), 0, 0);
    return all + side * 2;
}

void move_item(GameItem& to, GameItem& from) {
    to = from;
    GameString* strings[][2] = {{&to.id, &from.id}, {&to.title, &from.title}, {&to.path, &from.path}};
    for (auto& s : strings)
        if (s[1]->data == s[1]->local) s[0]->data = s[0]->local;
}

void add_item(GameVector<GameItem>& items) {
    if (items.count == items.capacity) {
        const size_t capacity = items.count + 4;
        auto* bigger = (GameItem*)game_new(game, capacity * sizeof(GameItem));
        for (size_t i = 0; i < items.count; ++i) move_item(bigger[i], items.data[i]);
        if (items.data) game_delete(game, items.data);
        items.data = bigger;
        items.capacity = capacity;
    }
    GameItem& item = items.data[items.count];
    std::memset(&item, 0, sizeof item);
    make(game, item.id, kMod);
    make(game, item.title, "Road Stakes");
    make(game, item.path, "");
    item.traits[0x62 - 0x58] = 7;  // the game's own starting value
    item.controls.data = (GameControl*)game_new(game, Count * sizeof(GameControl));
    item.controls.count = item.controls.capacity = Count;
    std::memset(item.controls.data, 0, Count * sizeof(GameControl));
    for (int i = 0; i < Count; ++i) {
        const Row& row = kRows[i];
        GameControl& c = item.controls.data[i];
        make(game, c.name, row.name);
        make(game, c.label, row.label);
        for (int e = 0; e < 2; ++e) make(game, c.ends[e], row.ends[e] ? row.ends[e] : "");
        make(game, c.same_as, "");
        c.one_way = row.one_way;
        c.press = row.press;
        c.action = uint8_t(0x21 + i);  // the game numbers a machine's controls from here
        const size_t keys = row.keys[1] ? 2 : 1;
        c.keys.data = (GameString*)game_new(game, keys * sizeof(GameString));
        c.keys.count = c.keys.capacity = keys;
        for (size_t k = 0; k < keys; ++k) make(game, c.keys.data[k], row.keys[k]);
    }
    ++items.count;
}

// The page draws ten fixed headings and nothing under any other, and puts every mod's controls under
// HYDRAULICS. Ours go under the heading of the game's own stick height control, ON FOOT.
void set_headings() {
    constexpr size_t kRowSize = 0x70, kHeading = 0x20, kStickHeight = 0x55;
    uint8_t* all = *((uint8_t** (*)())(game + kRegistry))();
    for (int row : rows)
        if (row >= 0) std::memcpy(all + row * kRowSize + kHeading, all + kStickHeight * kRowSize + kHeading, 8);
}

// The game lists its mods' controls at start and whenever the mods change.
void list_hook(GameVector<GameItem>* items) {
    add_item(*items);
    game_list(items);
    for (int i = 0; i < Count; ++i) {
        const std::string id = std::string("mod.") + kMod + "." + kRows[i].name;
        const struct { size_t size; const char* data; } view{id.size(), id.data()};
        rows[i] = ((int (*)(const void*))(game + kFindRow))(&view);
    }
    set_headings();
}

float axis_hook(void* all, int action, int device, const Input* input) {
    bindings = all;
    read_at = GetTickCount64();
    for (int c = 0; c < Count; ++c)
        for (int side = 0; side < 2; ++side) {
            down[c][side] = false;
            const Binding* b = binding(c, side);
            for (int choice = 0; b && choice < 2; ++choice, ++b) {
                const bool main = b->kind == 1   ? input->keys && b->code < 512 && input->keys[b->code]
                                  : b->kind == 2 ? b->code >= 1 && b->code <= 5 && (input->mouse >> (b->code - 1) & 1)
                                                 : false;
                if (main && (!b->with || ((bool (*)(const Binding*, const Input*))(game + kWithHeld))(b, input)))
                    down[c][side] = true;
            }
        }
    return game_axis(all, action, device, input);
}

}  // namespace

bool install(const MLApi* api) {
    game = api->game;
    return api->HookCall(kMod, kListCall, kList, (void*)&list_hook, (void**)&game_list) &&
           api->HookCall(kMod, kHeightKeyCall, kAxis, (void*)&axis_hook, (void**)&game_axis);
}

bool held(Control control, int side) { return GetTickCount64() - read_at < 250 && down[control][side]; }

std::string key_text(Control control, int side) {
    const Binding* b = binding(control, side);
    if (b && !b->kind) ++b;
    if (!b || !b->kind) return "-";
    GameString name;
    ((void* (*)(GameString*, const Binding*))(game + kName))(&name, b);
    const std::string text(name.data, name.size);
    clear(game, name);
    return text;
}

}  // namespace stakes::controls
