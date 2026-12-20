#include "slopes.hpp"
#include <cstdio>
#include <cstring>
#include <windows.h>

namespace stakes {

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
        // Files from 0.2 end before the smoothness, from 0.3 before the curve, and from 0.6 have one curve for both sides.
        const int read = std::sscanf(line, "%d %u %a %a %lf %lf %15s %lf %lf %lf %lf", &k.group, &k.id, &k.x, &k.z, &e.heading.x,
                        &e.heading.z, kind, &e.slope.percent, &e.slope.smooth, &e.slope.curve_before, &e.slope.curve_after);
        if (read < 11) e.slope.curve_after = e.slope.curve_before;  // 11 fields since 0.7
        if (read < 8 ||
            !std::isfinite(e.slope.percent) || !std::isfinite(e.slope.smooth) || !std::isfinite(e.slope.curve_before) ||
            !std::isfinite(e.slope.curve_after))
            continue;
        e.slope.crown = !std::strcmp(kind, "crown");
        e.slope.percent = std::clamp(e.slope.percent, -kMaxPercent, kMaxPercent);
        e.slope.smooth = std::clamp(e.slope.smooth, 10.0, 100.0);
        e.slope.curve_before = std::clamp(e.slope.curve_before, -kMaxCurve, kMaxCurve);
        e.slope.curve_after = std::clamp(e.slope.curve_after, -kMaxCurve, kMaxCurve);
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

bool SlopeBook::write(const std::vector<StickKey>& road, const std::vector<Slope>& slopes) {
    std::lock_guard<std::mutex> hold(lock_);
    for (size_t i = 0; i < road.size() && i < slopes.size(); ++i)
        if (!slopes[i].passing) entries_[road[i]] = {slopes[i], heading_at(road, i)};
    return save();
}

bool SlopeBook::save() const {
    const std::wstring fresh = path_ + L".new";
    FILE* f = _wfopen(fresh.c_str(), L"w");
    if (!f) return false;
    for (const auto& [k, e] : entries_)
        std::fprintf(f, "%d %u %a %a %.6f %.6f %s %.3f %.0f %.0f %.0f\n", k.group, k.id, k.x, k.z, e.heading.x, e.heading.z,
                     e.slope.crown ? "crown" : "tilt", e.slope.percent, e.slope.smooth, e.slope.curve_before, e.slope.curve_after);
    const bool ok = !std::ferror(f);
    return !std::fclose(f) && ok && MoveFileExW(fresh.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING);
}

}  // namespace stakes
