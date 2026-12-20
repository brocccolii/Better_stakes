// Shares slopes with the other players in a session. The game links every pair of players with
// Steam networking; the mod learns who they are from those links and sends its own messages
// through Steam's message API on a channel the game does not use. Players without the mod
// ignore them.
#pragma once
#include "slopes.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <map>
#include <mutex>
#include <set>

namespace stakes::sync {

// Starts watching the game's links. changed runs, on the game's main thread, after another
// player's slopes were taken.
// log notes what happens, for finding out why sharing did not work.
bool install(uint8_t* game, SlopeBook* book, std::function<void()> changed, std::function<void(const std::string&)> log);

// Sends sticks this player just set.
void share(const std::vector<Record>& records);

// The wire format.
std::vector<uint8_t> encode(const std::vector<Record>& records);
bool decode(const uint8_t* data, size_t size, std::vector<Record>& records);

// Steam's part, which the tests stand in for.
struct Steam {
    bool (*send)(uint64_t to, const void* data, uint32_t size);
    // Fills from and data with one waiting message; false when none is waiting.
    bool (*receive)(uint64_t& from, std::vector<uint8_t>& data);
    void (*accept)(uint64_t from);
};

// One player's side of the sharing. The mod has one; the tests make one per player.
class Session {
public:
    Session(SlopeBook* book, Steam steam, std::function<void()> changed,
            std::function<void(const std::string&)> log = nullptr)
        : book_(book), steam_(steam), changed_(std::move(changed)), log_(std::move(log)) {}
    void linked(uint32_t connection, uint64_t peer, uint64_t now_ms);
    void closed(uint32_t connection);
    void session_asked(uint64_t peer);
    void tick(uint64_t now_ms);
    void share(const std::vector<Record>& records);
    void note(const std::string& text) const {
        if (log_) log_(text);
    }

private:
    void send_to(uint64_t peer, const std::vector<Record>& records);

    SlopeBook* book_;
    Steam steam_;
    std::function<void()> changed_;
    std::function<void(const std::string&)> log_;
    std::mutex lock_;  // Steam calls come from the game's threads
    std::map<uint32_t, uint64_t> links_;      // the game's connection handles, to Steam IDs
    std::map<uint64_t, uint64_t> linked_at_;  // peers, and when they appeared
    std::map<uint64_t, int> resends_;
    std::set<uint64_t> asked_;                // sessions asked for before the game's link was seen
    std::set<uint64_t> strangers_;            // players whose messages were dropped, noted once each
    size_t shared_ = 0, taken_ = 0;           // changes since the last summary
    uint64_t summary_at_ = 0;
};

}  // namespace stakes::sync
