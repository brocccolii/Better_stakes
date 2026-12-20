#include "panel.hpp"
#include <cfloat>
#include <cstring>
#include <windows.h>

namespace stakes {
namespace {

struct Pair { float x, y; };

// Dear ImGui as built into the game.
struct Gui {
    uint8_t* game;
    template <class F> F at(uint32_t rva) const { return (F)(game + rva); }

    // The game's HUD scale: pushes a font size and style for as long as the buffer is in use.
    void begin_scale(void* keep) const { at<void (*)(void*)>(0x133bd10)(keep); }
    void end_scale(void* keep) const { at<void (*)(void*)>(0x133bea0)(keep); }
    float font_size() const { return *at<const float* (*)()>(0x1834910)(); }
    void* regular() const { return at<void* (*)()>(0x1844090)(); }
    void* bold() const { return at<void* (*)(int)>(0x13786b0)(1); }
    Pair display() const {
        Pair p;
        std::memcpy(&p, at<const uint8_t* (*)()>(0x18403e0)() + 8, sizeof p);
        return p;
    }
    void next_window(Pair pos, Pair size) const {
        const Pair corner{0, 0};
        at<void (*)(const Pair*, int, const Pair*)>(0x1843e50)(&pos, 1, &corner);
        at<void (*)(const Pair*, int)>(0x1843e90)(&size, 1);
    }
    // The flags of the game's own card: no decoration, no input, no focus, not saved.
    void begin(const char* name) const { at<bool (*)(const char*, bool*, int)>(0x186ae10)(name, nullptr, 0x312ab); }
    void end() const { at<void (*)()>(0x1877730)(); }
    void* draw_list() const { return at<void* (*)()>(0x1844050)(); }
    float width(void* font, float size, const std::string& s) const {
        const uint64_t both = at<uint64_t (*)(void*, float, float, float, const char*, const char*, const char**)>(
            0x18b7af0)(font, size, FLT_MAX, 0, s.c_str(), nullptr, nullptr);
        float x;
        std::memcpy(&x, &both, 4);
        return x;
    }
    void fill(void* list, Pair a, Pair b, uint32_t colour, float round) const {
        at<void (*)(void*, const Pair*, const Pair*, uint32_t, float, int)>(0x18a34e0)(list, &a, &b, colour, round, 0);
    }
    void frame(void* list, Pair a, Pair b, uint32_t colour, float round, float thick) const {
        at<void (*)(void*, const Pair*, const Pair*, uint32_t, float, float, int)>(0x18a33d0)(list, &a, &b, colour, round,
                                                                                         thick, 0);
    }
    void text(void* list, void* font, float size, Pair at_, uint32_t colour, const std::string& s) const {
        at_ = {std::floor(at_.x + 0.5f), std::floor(at_.y + 0.5f)};
        at<void (*)(void*, void*, float, const Pair*, uint32_t, const char*, const char*, float, const void*)>(
            0x18b8bb0)(list, font, size, &at_, colour, s.c_str(), nullptr, 0, nullptr);
    }
};

float draw(const Gui& gui, const std::vector<PanelRow>& rows, float y) {
    const float unit = gui.font_size(), size = unit * 0.72f, gap = unit * 0.3f, pad = unit * 0.55f;
    const float cap = unit * 0.98f, line = unit * 1.22f;
    if (!(unit > 1 && unit < 500)) return y;
    void *regular = gui.regular(), *bold = gui.bold();
    const auto cap_width = [&](const std::string& key) { return std::max(cap, gui.width(bold, size, key) + gap * 2); };

    float keys = 0, labels = 0, values = 0;
    for (const PanelRow& r : rows) {
        float w = 0;
        for (const std::string& k : r.keys)
            if (!k.empty()) w += cap_width(k) + gap;
        keys = std::max(keys, w);
        labels = std::max(labels, gui.width(regular, size, r.label));
        values = std::max(values, gui.width(bold, size, r.value));
    }
    const Pair box{pad * 2 + keys + gap + labels + unit + values, pad * 2 + line * rows.size() - (line - cap)};
    const Pair screen = gui.display();
    const Pair top{std::floor((screen.x - box.x) / 2), std::floor(y - unit * 0.5f - box.y)};

    gui.next_window(top, box);
    gui.begin("Road stakes keys");
    void* list = gui.draw_list();
    gui.fill(list, top, {top.x + box.x, top.y + box.y}, 0x9c100e0c, unit * 0.35f);
    float at = top.y + pad;
    for (const PanelRow& r : rows) {
        const float words = at + (cap - size) / 2;
        float x = top.x + pad;
        for (const std::string& k : r.keys) {
            if (k.empty()) continue;
            const float w = cap_width(k);
            gui.frame(list, {x, at}, {x + w, at + cap}, 0x6effffff, unit * 0.18f, std::max(1.0f, unit * 0.06f));
            gui.text(list, bold, size, {x + (w - gui.width(bold, size, k)) / 2, words}, 0xf5ffffff, k);
            x += w + gap;
        }
        gui.text(list, regular, size, {top.x + pad + keys + gap, words}, 0xc8ffffff, r.label);
        gui.text(list, bold, size, {top.x + box.x - pad - gui.width(bold, size, r.value), words}, 0xf5ffffff, r.value);
        at += line;
    }
    gui.end();
    return top.y;
}

}  // namespace

float draw_panel(uint8_t* game, const std::vector<PanelRow>& rows, float y) {
    const Gui gui{game};
    alignas(16) uint8_t keep[0x80] = {};
    gui.begin_scale(keep);
    const float top = draw(gui, rows, y);
    gui.end_scale(keep);
    return top;
}

}  // namespace stakes
