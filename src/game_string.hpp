// Strings that the game owns: libstdc++'s std::string, filled with the game's own allocator.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>

namespace stakes {

struct GameString {
    char* data;
    size_t size;
    union { char local[16]; size_t capacity; };
};
static_assert(sizeof(GameString) == 0x20);

inline void* game_new(uint8_t* game, size_t n) { return ((void* (*)(size_t))(game + 0x1cfa9f0))(n); }
inline void game_delete(uint8_t* game, void* p) { ((void (*)(void*))(game + 0x1cfa970))(p); }

inline void clear(uint8_t* game, GameString& s) {
    if (s.data != s.local) game_delete(game, s.data);
    s.data = s.local;
    s.size = 0;
    s.local[0] = 0;
}

inline void append(uint8_t* game, GameString& s, const std::string& text) {
    const bool local = s.data == s.local;
    const size_t size = s.size + text.size();
    if (size > (local ? 15 : s.capacity)) {
        char* bigger = (char*)game_new(game, size + 1);
        std::memcpy(bigger, s.data, s.size);
        if (!local) game_delete(game, s.data);
        s.data = bigger;
        s.capacity = size;
    }
    std::memcpy(s.data + s.size, text.data(), text.size());
    s.data[s.size = size] = 0;
}

inline void make(uint8_t* game, GameString& s, const std::string& text) {
    s.data = s.local;
    s.size = 0;
    s.local[0] = 0;
    append(game, s, text);
}

}  // namespace stakes
