// Road surface through an ordered run of grade stakes: rounded corners plus cross slope.
// Knows nothing about the game, so it can be tested on its own.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace stakes {

struct Vec2 { double x = 0, z = 0; };
inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.z + b.z}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.z - b.z}; }
inline Vec2 operator*(Vec2 a, double k) { return {a.x * k, a.z * k}; }
inline double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.z * b.z; }
inline double cross(Vec2 a, Vec2 b) { return a.x * b.z - a.z * b.x; }
inline double length(Vec2 a) { return std::hypot(a.x, a.z); }

// How far a slope has changed over at t (0 to 1) between two stakes. Each stake holds its own slope
// for a while; its smoothness (0 to 1) is how much of its half of the way goes to the change.
inline double changeover(double t, double smooth_a, double smooth_b) {
    const double start = 0.5 - smooth_a / 2, end = 0.5 + smooth_b / 2;
    if (end - start < 1e-9) return t < 0.5 ? 0 : 1;
    const double u = std::clamp((t - start) / (end - start), 0.0, 1.0);
    return u * u * (3 - 2 * u);
}

// Slopes are rise over run, 0.02 = 2 %.
struct Stake {
    Vec2 at;
    double height = 0;
    double tilt = 0;   // positive raises the +offset side
    double crown = 0;  // positive lowers both edges
    double smooth = 1;
    // How the climb behaves on each side of this stake, toward the stake before it and after it in
    // road order, -2 to 2. 0: straight, changing sharply here. 1: rolls smoothly through.
    // Up to 2: also steepens toward a sharp stake on that side. Below 0: steepens toward this stake,
    // for the face of a jump.
    double curve_before = 0, curve_after = 0;
    bool sets_slope = true;  // false: the slope just passes through on its way between other stakes
};

struct RoadSettings {
    double corner_radius = 0;   // metres; shrinks by itself where stakes are too close. Curves pass through their stakes
    double half_width = 4;      // metres; the cross slope levels off past the road's edge
};

struct RoadSample {
    double height = 0;
    double station = 0;  // metres along the centre line
    double offset = 0;   // signed metres from the centre line
};

class RoadProfile {
public:
    RoadProfile(const std::vector<Stake>& input, RoadSettings settings) : settings_(settings) {
        std::vector<Stake> stakes;
        for (const Stake& s : input)
            if (stakes.empty() || length(s.at - stakes.back().at) > 1e-6) stakes.push_back(s);
        if (stakes.size() < 2) return;

        // Each corner is pushed outward until the middle of its curve lands on the stake itself.
        // Moving one corner turns its neighbours, so settle them all together.
        std::vector<Vec2> corners;
        for (const Stake& s : stakes) corners.push_back(s.at);
        for (int round = 0; round < 500; ++round) {
            double moved = 0;
            for (size_t i = 1; i + 1 < stakes.size(); ++i) {
                const Turn t = turn_at(stakes, corners, i);
                const Vec2 target = stakes[i].at + t.outward * (t.tangent * std::tan(std::abs(t.angle) / 4));
                const Vec2 step = (target - corners[i]) * 0.6;
                corners[i] = corners[i] + step;
                moved = std::max(moved, length(step));
            }
            if (moved < 1e-7) break;
        }

        Vec2 from = corners.front();
        grade_.push_back({0, stakes.front()});
        for (size_t i = 1; i + 1 < stakes.size(); ++i) {
            const Turn t = turn_at(stakes, corners, i);
            const double half_tan = std::tan(std::abs(t.angle) / 2);
            if (t.tangent < 1e-6 || half_tan < 1e-9) {
                add_line(from, corners[i], t.in);
                grade_.push_back({total_, stakes[i]});
                from = corners[i];
                continue;
            }
            add_line(from, corners[i] - t.in * t.tangent, t.in);
            const double start = total_;
            add_arc(corners[i] - t.in * t.tangent, t.in, t.tangent / half_tan, t.angle);
            grade_.push_back({(start + total_) / 2, stakes[i]});
            from = corners[i] + t.out * t.tangent;
        }
        const Vec2 last = corners.back() - corners[corners.size() - 2];
        add_line(from, corners.back(), last * (1 / length(last)));
        grade_.push_back({total_, stakes.back()});
        shape_hills();
    }

    bool has_hills() const { return has_hills_; }

    // Height of the centre line where a curved stake shapes it. False on plain straight climbs.
    bool hill_at(double s, double& height) const {
        for (size_t i = 1; i < grade_.size(); ++i) {
            const GradePoint &a = grade_[i - 1], &b = grade_[i];
            if (s > b.station && i + 1 < grade_.size()) continue;
            const double run = b.station - a.station;
            if (run <= 0 || (a.stake.curve_after == 0 && b.stake.curve_before == 0)) return false;
            const double t = std::clamp((s - a.station) / run, 0.0, 1.0), u = 1 - t;
            height = a.stake.height * u * u * (1 + 2 * t) + b.stake.height * t * t * (3 - 2 * t) +
                     run * t * u * (climbs_[i - 1].leaving * u - climbs_[i - 1].arriving * t);
            return true;
        }
        return false;
    }

    bool valid() const { return !pieces_.empty(); }
    double total_length() const { return total_; }

    RoadSample sample(Vec2 q) const {
        RoadSample best;
        double best_dist = INFINITY;
        for (const Piece& p : pieces_) {
            double along, offset, dist;
            p.nearest(q, along, offset, dist);
            if (dist < best_dist) {
                best_dist = dist;
                best.station = p.station + along;
                best.offset = offset;
            }
        }
        const Stake on = on_stake_line(best.station);
        best.height = on.height;
        hill_at(best.station, best.height);
        best.height += cross_height(on, best.offset);
        return best;
    }

    double cross_height(const Stake& on, double offset) const {
        const double d = std::clamp(offset, -settings_.half_width, settings_.half_width);
        return on.tilt * d - on.crown * std::abs(d);
    }

    // The matching place on the straight stake-to-stake line, with the height and slopes there.
    Stake on_stake_line(double s) const {
        if (grade_.empty()) return {};
        for (size_t i = 1; i < grade_.size(); ++i) {
            if (s > grade_[i].station) continue;
            const GradePoint &a = grade_[i - 1], &b = grade_[i];
            const double run = b.station - a.station;
            const double t = run > 0 ? (s - a.station) / run : 1;
            const auto mix = [t](double x, double y) { return x + (y - x) * t; };
            Stake on{a.stake.at + (b.stake.at - a.stake.at) * t, mix(a.stake.height, b.stake.height)};
            slope_at(s, on);
            return on;
        }
        Stake on = grade_.back().stake;
        slope_at(s, on);
        return on;
    }

    // Centre line as short chords on the curves and single runs on the straights.
    std::vector<Vec2> outline(double chord) const {
        std::vector<Vec2> points;
        if (pieces_.empty()) return points;
        points.push_back(pieces_.front().start);
        for (const Piece& p : pieces_) {
            const int n = p.radius == 0 ? 1 : std::max(2, int(std::ceil(p.len / chord)));
            for (int i = 1; i <= n; ++i) points.push_back(p.at(p.len * i / n));
        }
        return points;
    }

    // Centre line point at a station, for drawing.
    Vec2 point(double station) const {
        for (const Piece& p : pieces_)
            if (station <= p.station + p.len) return p.at(std::max(0.0, station - p.station));
        return pieces_.empty() ? Vec2{} : pieces_.back().at(pieces_.back().len);
    }

private:
    struct Piece {
        Vec2 start, dir;        // dir is the unit heading at start
        double len = 0, station = 0;
        double radius = 0;      // 0 for a straight
        double side = 1;        // +1 turns toward +offset, -1 away

        Vec2 normal() const { return {-dir.z, dir.x}; }
        Vec2 centre() const { return start + normal() * (side * radius); }

        Vec2 at(double s) const {
            if (radius == 0) return start + dir * s;
            const double a = s / radius;
            return start + dir * (radius * std::sin(a)) + normal() * (side * radius * (1 - std::cos(a)));
        }

        void nearest(Vec2 q, double& along, double& offset, double& dist) const {
            if (radius == 0) {
                along = std::clamp(dot(q - start, dir), 0.0, len);
                offset = cross(dir, q - start);
            } else {
                const Vec2 r = q - centre();
                const double sweep = len / radius;
                double a = std::atan2(dot(r, dir), -side * dot(r, normal()));
                // Send angles outside the arc to whichever end is closer.
                const double middle = sweep / 2, pi = std::acos(-1.0);
                if (a < middle - pi) a += 2 * pi;
                along = std::clamp(a, 0.0, sweep) * radius;
                offset = side * (radius - length(r));
            }
            dist = length(q - at(along));
        }
    };
    // The climb, rise over run, at both ends of every run between stakes.
    void shape_hills() {
        const size_t n = grade_.size();
        const auto run = [&](size_t i) { return grade_[i + 1].station - grade_[i].station; };
        const auto climb = [&](size_t i) {
            return run(i) > 0 ? (grade_[i + 1].stake.height - grade_[i].stake.height) / run(i) : 0;
        };
        // Through a fully curved stake: level on a top, in a dip and at the road's ends, otherwise a
        // mean of both climbs that never overshoots a neighbouring stake.
        std::vector<double> through(n, 0);
        for (size_t i = 1; i + 1 < n; ++i) {
            const double a = climb(i - 1), b = climb(i);
            if (a * b <= 0) continue;
            const double wa = 2 * run(i) + run(i - 1), wb = run(i) + 2 * run(i - 1);
            through[i] = (wa + wb) / (wa / a + wb / b);
        }
        for (size_t i = 0; i + 1 < n; ++i) {
            // Each end has a climb it aims for and a weight for it. The rest is left free, which makes a
            // ramp keep steepening to its lip. As a free end depends on the other, both are solved
            // together. Between 0 and 3 times the straight climb the road never overshoots a stake.
            const double g = climb(i), c = grade_[i].stake.curve_after, d = grade_[i + 1].stake.curve_before;
            const double wa = c < 0 ? -c / 2 : std::min(c, 1.0), wb = d < 0 ? -d / 2 : std::min(d, 1.0);
            const double aim_a = c < 0 ? 3 * g : through[i], aim_b = d < 0 ? 3 * g : through[i + 1];
            const double ka = (1 - wa) * (1 + std::max(d - 1, 0.0)) / 2, kb = (1 - wb) * (1 + std::max(c - 1, 0.0)) / 2;
            const double a = wa * aim_a + ka * 3 * g, b = wb * aim_b + kb * 3 * g;
            const double leaving = (a - ka * b) / (1 - ka * kb), arriving = b - kb * leaving;
            const double low = std::min(0.0, 3 * g), high = std::max(0.0, 3 * g);
            climbs_.push_back({std::clamp(leaving, low, high), std::clamp(arriving, low, high)});
            has_hills_ = has_hills_ || c != 0 || d != 0;
        }
    }

    void slope_at(double s, Stake& on) const {
        const GradePoint *before = nullptr, *after = nullptr;
        for (const GradePoint& g : grade_) {
            if (!g.stake.sets_slope) continue;
            if (g.station > s) {
                after = &g;
                break;
            }
            before = &g;
        }
        if (!before) before = after;
        if (!after) after = before;
        if (!before) {
            on.tilt = on.crown = 0;
            return;
        }
        const double run = after->station - before->station;
        const double done = run > 0 ? changeover((s - before->station) / run, before->stake.smooth, after->stake.smooth) : 0;
        on.tilt = before->stake.tilt + (after->stake.tilt - before->stake.tilt) * done;
        on.crown = before->stake.crown + (after->stake.crown - before->stake.crown) * done;
    }

    struct Turn {
        Vec2 in, out, outward;  // unit headings, and the way from the curve to its corner
        double angle = 0;       // signed, radians
        double tangent = 0;     // metres from the corner to where the curve starts
    };

    Turn turn_at(const std::vector<Stake>& stakes, const std::vector<Vec2>& corners, size_t i) const {
        Turn t;
        const Vec2 a = corners[i] - corners[i - 1], b = corners[i + 1] - corners[i];
        const double a_len = length(a), b_len = length(b);
        if (a_len < 1e-9 || b_len < 1e-9) return t;
        t.in = a * (1 / a_len);
        t.out = b * (1 / b_len);
        t.angle = std::atan2(cross(t.in, t.out), dot(t.in, t.out));
        const Vec2 o = t.in - t.out;
        if (length(o) > 1e-9) t.outward = o * (1 / length(o));

        // Neighbouring curves share the run between them; a run that ends the road is nearly free.
        // Limits from the stakes themselves stop a huge radius from pushing a corner away for ever.
        const double before = i == 1 ? 0.9 : 0.5, after = i + 2 == corners.size() ? 0.9 : 0.5;
        const double room = std::min({a_len * before, b_len * after,
                                      length(stakes[i].at - stakes[i - 1].at) * before,
                                      length(stakes[i + 1].at - stakes[i].at) * after});
        t.tangent = std::min(settings_.corner_radius * std::tan(std::abs(t.angle) / 2), room);
        return t;
    }

    struct GradePoint { double station; Stake stake; };

    void add_line(Vec2 a, Vec2 b, Vec2 dir) {
        const double len = length(b - a);
        if (len < 1e-9) return;
        pieces_.push_back({a, dir, len, total_});
        total_ += len;
    }
    void add_arc(Vec2 a, Vec2 dir, double radius, double turn) {
        const double len = radius * std::abs(turn);
        pieces_.push_back({a, dir, len, total_, radius, turn > 0 ? 1.0 : -1.0});
        total_ += len;
    }
    RoadSettings settings_;
    std::vector<Piece> pieces_;
    std::vector<GradePoint> grade_;
    struct Climb { double leaving, arriving; };
    std::vector<Climb> climbs_;
    bool has_hills_ = false;
    double total_ = 0;
};

}  // namespace stakes
