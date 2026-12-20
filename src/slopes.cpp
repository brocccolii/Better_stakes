#include "slopes.hpp"
#include <cstdio>
#include <cstring>
#include <windows.h>

namespace stakes {
namespace {

uint64_t now_ms() {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return ((uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) - 116444736000000000ull) / 10000;
}

Slope clamped(Slope s) {
    s.percent = std::clamp(s.percent, -kMaxPercent, kMaxPercent);
    s.smooth = std::clamp(s.smooth, 10.0, 100.0);
    s.curve_before = std::clamp(s.curve_before, -kMaxCurve, kMaxCurve);
    s.curve_after = std::clamp(s.curve_after, -kMaxCurve, kMaxCurve);
    s.passing = false;
    return s;
}

}  // namespace

Vec2 heading_at(const std::vector<StickKey>& road, size_t i) {
    const StickKey &a = road[i ? i - 1 : 0], &b = road[std::min(i + 1, road.size() - 1)];
    const Vec2 d{double(b.x) - a.x, double(b.z) - a.z};
    const double len = length(d);
    return len > 0 ? d * (1 / len) : Vec2{1, 0};
}

void SlopeBook::open(std::wstring path) {
    std::lock_guard<std::mutex> hold(lock_);
    path_ = std::move(path);
    entries_.clear();
    FILE* f = _wfopen(path_.c_str(), L"r");
    if (!f) return;
    char line[256], kind[16];
    while (std::fgets(line, sizeof line, f)) {
        StickKey k;
        Entry e;
        // Files from 0.2 end before the smoothness, from 0.3 before the curve, from 0.6 have one curve
        // for both sides, and from 0.7 have no stamp.
        unsigned long long stamp = 0;
        const int read = std::sscanf(line, "%d %u %a %a %lf %lf %15s %lf %lf %lf %lf %llu", &k.group, &k.id, &k.x, &k.z,
                                     &e.heading.x, &e.heading.z, kind, &e.slope.percent, &e.slope.smooth,
                                     &e.slope.curve_before, &e.slope.curve_after, &stamp);
        if (read < 11) e.slope.curve_after = e.slope.curve_before;
        e.stamp = read >= 12 ? stamp : 0;
        if (read < 8 ||
            !std::isfinite(e.slope.percent) || !std::isfinite(e.slope.smooth) || !std::isfinite(e.slope.curve_before) ||
            !std::isfinite(e.slope.curve_after))
            continue;
        e.slope.crown = !std::strcmp(kind, "crown");
        e.slope = clamped(e.slope);
        entries_[k] = e;
    }
    std::fclose(f);
}

std::vector<Slope> SlopeBook::read(const std::vector<StickKey>& road, Slope fallback) const {
    std::vector<Slope> slopes(road.size(), fallback);
    std::lock_guard<std::mutex> hold(lock_);
    int last = -1;
    for (int i = 0; i < int(road.size()); ++i) {
        const auto found = entries_.find(road[i]);
        if (found == entries_.end()) continue;
        Slope s = found->second.slope;
        if (dot(found->second.heading, heading_at(road, i)) < 0) {  // the game reversed the road
            if (!s.crown) s.percent = -s.percent;
            std::swap(s.curve_before, s.curve_after);
        }
        slopes[i] = s;
        for (int j = last + 1; j < i; ++j) {
            if (last < 0) {
                slopes[j] = s;
                slopes[j].curve_before = slopes[j].curve_after = 0;
                continue;
            }
            const Slope& from = slopes[last];
            double before = 0, after = 0;
            for (int k = last; k < i; ++k)
                (k < j ? before : after) += std::hypot(road[k + 1].x - road[k].x, road[k + 1].z - road[k].z);
            const double run = before + after;
            const double done = run > 0 ? changeover(before / run, from.smooth / 100, s.smooth / 100) : 0;
            Slope& here = slopes[j];
            here = done < 0.5 ? from : s;
            here.percent = from.crown == s.crown ? from.percent + (s.percent - from.percent) * done
                                                 : here.percent * (done < 0.5 ? 1 - done : done);
            here.curve_before = here.curve_after = 0;  // a hill curve belongs to its own stick
            here.passing = true;
        }
        last = i;
    }
    for (size_t j = size_t(last + 1); last >= 0 && j < road.size(); ++j) {
        slopes[j] = slopes[last];
        slopes[j].curve_before = slopes[j].curve_after = 0;
    }
    return slopes;
}

bool SlopeBook::write(const std::vector<StickKey>& road, const std::vector<Slope>& slopes, std::vector<Record>* changed) {
    std::lock_guard<std::mutex> hold(lock_);
    uint64_t stamp = now_ms();
    for (const auto& [k, e] : entries_) stamp = std::max(stamp, e.stamp + 1);  // newer than anything here
    for (size_t i = 0; i < road.size() && i < slopes.size(); ++i) {
        if (slopes[i].passing) continue;
        const Entry e{clamped(slopes[i]), heading_at(road, i), stamp};
        entries_[road[i]] = e;
        if (changed) changed->push_back({road[i], e.slope, e.heading, e.stamp});
    }
    return save();
}

std::vector<Record> SlopeBook::all() const {
    std::lock_guard<std::mutex> hold(lock_);
    std::vector<Record> records;
    for (const auto& [k, e] : entries_) records.push_back({k, e.slope, e.heading, e.stamp});
    return records;
}

size_t SlopeBook::merge(const std::vector<Record>& records) {
    std::lock_guard<std::mutex> hold(lock_);
    size_t taken = 0;
    for (const Record& r : records) {
        const auto found = entries_.find(r.key);
        if (found != entries_.end() && found->second.stamp >= r.stamp) continue;
        const double len = length(r.heading);
        entries_[r.key] = {clamped(r.slope), len > 0 ? r.heading * (1 / len) : Vec2{1, 0}, r.stamp};
        ++taken;
    }
    if (taken) save();
    return taken;
}

bool SlopeBook::save() const {
    const std::wstring fresh = path_ + L".new";
    FILE* f = _wfopen(fresh.c_str(), L"w");
    if (!f) return false;
    for (const auto& [k, e] : entries_)
        std::fprintf(f, "%d %u %a %a %.6f %.6f %s %.3f %.0f %.0f %.0f %llu\n", k.group, k.id, k.x, k.z, e.heading.x, e.heading.z,
                     e.slope.crown ? "crown" : "tilt", e.slope.percent, e.slope.smooth, e.slope.curve_before, e.slope.curve_after,
                     (unsigned long long)e.stamp);
    const bool ok = !std::ferror(f);
    return !std::fclose(f) && ok && MoveFileExW(fresh.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING);
}

}  // namespace stakes
