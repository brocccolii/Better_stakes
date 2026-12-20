// The slope and hill curve set at each grade stick. Kept in the mod's own file, so the game's saves stay as they are.
#pragma once
#include "road_profile.hpp"
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

namespace stakes {

constexpr double kMaxPercent = 100;  // 45 degrees
constexpr double kMaxCurve = 200;

struct Slope {
    bool crown = false;
    double percent = 0;
    double smooth = 100;   // percent: how gradually it changes toward the next stakes
    double curve_before = 0, curve_after = 0;  // percent, in road order: Stake::curve_before and after
    bool passing = false;  // not set here: the slope is on its way between two sticks that set it
    bool operator==(const Slope& o) const {
        return crown == o.crown && percent == o.percent && smooth == o.smooth && curve_before == o.curve_before &&
               curve_after == o.curve_after;
    }
};

// One stick as the game identifies it. The exact position tells apart sticks from different sites.
struct StickKey {
    int group = 0;
    unsigned id = 0;
    float x = 0, z = 0;
    bool operator<(const StickKey& o) const {
        return std::tie(group, id, x, z) < std::tie(o.group, o.id, o.x, o.z);
    }
};

// One stick's slope as it is saved and sent to other players. The stamp is when it was set, in
// milliseconds, so the newest wins when two players set the same stick.
struct Record {
    StickKey key;
    Slope slope;
    Vec2 heading;
    uint64_t stamp = 0;
};

// Which way the road runs at a stick, as a unit vector.
Vec2 heading_at(const std::vector<StickKey>& road, size_t i);

class SlopeBook {
public:
    void open(std::wstring path);
    // Slopes for sticks in road order. A stick without its own takes it from its neighbours on the road.
    std::vector<Slope> read(const std::vector<StickKey>& road, Slope fallback) const;
    // Sets every stick of the road but the passing ones, and saves. Naming the neighbours too keeps
    // them from taking on a change made at one stick.
    // Fills changed, when given, with what was written.
    bool write(const std::vector<StickKey>& road, const std::vector<Slope>& slopes,
               std::vector<Record>* changed = nullptr);
    // Everything, for a player who joins.
    std::vector<Record> all() const;
    // Takes what another player sent where it is newer than what is here, and saves. Returns how
    // many sticks changed.
    size_t merge(const std::vector<Record>& records);

private:
    // The game may reverse a road's order when sticks are added. The heading at the time keeps
    // the raised side where the player put it.
    struct Entry { Slope slope; Vec2 heading; uint64_t stamp = 0; };
    bool save() const;

    mutable std::mutex lock_;
    std::map<StickKey, Entry> entries_;
    std::wstring path_;
};

}  // namespace stakes
