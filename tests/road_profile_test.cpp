#include "../src/road_profile.hpp"
#include <cstdio>
#include <random>

using namespace stakes;

static int failures = 0;
static void near(const char* what, double got, double want, double tol = 1e-6) {
    const bool ok = std::abs(got - want) <= tol;
    if (!ok) ++failures;
    std::printf("%s %-52s got %.6f want %.6f\n", ok ? "ok  " : "FAIL", what, got, want);
}

// Largest height jump between points 1 cm apart along a line parallel to the centre line.
static double worst_step(const RoadProfile& road, double offset) {
    double worst = 0, last = 0;
    for (double s = 0.01; s < road.total_length() - 0.01; s += 0.01) {
        const Vec2 a = road.point(s), b = road.point(s + 0.005);
        const Vec2 d = (b - a) * (1 / length(b - a));
        const double h = road.sample(a + Vec2{-d.z, d.x} * offset).height;
        if (s > 0.015) worst = std::max(worst, std::abs(h - last));
        last = h;
    }
    return worst;
}

int main() {
    const std::vector<Stake> bend = {{{0, 0}, 10}, {{40, 0}, 12}, {{40, 40}, 11}};
    const std::vector<Stake> other_way = {{{0, 0}, 10}, {{40, 0}, 12}, {{40, -40}, 11}};

    RoadProfile sharp(bend, {});
    near("sharp: length", sharp.total_length(), 80);
    near("sharp: height at corner stake", sharp.sample({40, 0}).height, 12);
    near("sharp: halfway up first leg", sharp.sample({20, 3}).height, 11);

    for (const auto* stakes : {&bend, &other_way}) {
        const double side = stakes == &bend ? 1 : -1;
        RoadProfile round(*stakes, {15, 4});
        const Vec2 stake{40, 0}, mid = round.point(round.total_length() / 2);
        near("round: the curve's middle is on the stake", length(mid - stake), 0, 1e-5);
        const Vec2 inward = Vec2{-1, side} * std::sqrt(0.5), centre = stake + inward * 15;
        for (double s : {-5.0, 5.0})
            near("round: keeps the 15 m radius", length(round.point(round.total_length() / 2 + s) - centre), 15, 1e-5);
        near("round: height at the stake", round.sample(stake).height, 12, 1e-5);
        near("round: start height kept", round.sample({0, 0}).height, 10);
        near("round: end height kept", round.sample({40, 40 * side}).height, 11);
        double off = 0;
        for (double s = 0; s <= round.total_length(); s += 0.25) {
            const RoadSample r = round.sample(round.point(s));
            off = std::max({off, std::abs(r.offset), std::abs(r.station - s)});
        }
        near("round: centre line maps back to itself", off, 0, 1e-6);

        std::vector<Stake> tilted = *stakes;
        for (Stake& s : tilted) s.tilt = 0.04;
        RoadProfile tilt(tilted, {15, 4});
        const Vec2 in = (centre - mid) * (1 / 15.0);
        near("tilt: 3 m inside the bend", tilt.sample(mid + in * 3).height, 12 + side * 0.12, 1e-5);
        near("tilt: 3 m outside the bend", tilt.sample(mid - in * 3).height, 12 - side * 0.12, 1e-5);
        near("tilt: no jumps left of centre", worst_step(tilt, 3) < 0.002, 1);
        near("tilt: no jumps right of centre", worst_step(tilt, -3) < 0.002, 1);
    }

    RoadProfile crown({{{0, 0}, 5, 0, 0.02}, {{100, 0}, 5, 0, 0.02}}, {0, 4});
    near("crown: centre", crown.sample({50, 0}).height, 5);
    near("crown: left edge", crown.sample({50, 4}).height, 4.92);
    near("crown: right edge", crown.sample({50, -4}).height, 4.92);
    near("crown: levels off past the edge", crown.sample({50, 9}).height, 4.92);

    RoadProfile blend({{{0, 0}, 5}, {{50, 0}, 5, 0.06}, {{100, 0}, 5}}, {0, 4});
    near("banked stake: full slope at the stake", blend.sample({50, 2}).height, 5.12);
    near("banked stake: half way out, half the slope", blend.sample({25, 2}).height, 5.06);
    near("banked stake: level at the next stake", blend.sample({100, 2}).height, 5);

    near("smooth: eases out of a stake", blend.sample({5, 2}).height, 5 + 0.12 * 0.028);
    RoadProfile quick({{{0, 0}, 5, 0, 0, 0.2}, {{50, 0}, 5, 0.06, 0, 0.2}}, {0, 4});
    near("sharp: holds the first slope to 40 %", quick.sample({19.9, 2}).height, 5);
    near("sharp: holds the next from 60 %", quick.sample({30.1, 2}).height, 5.12);
    near("sharp: half way at the middle", quick.sample({25, 2}).height, 5.06);
    const Stake through{{20, 0}, 5, 0, 0, 1, 0, 0, false};
    RoadProfile passing({{{0, 0}, 5}, through, {{50, 0}, 5, 0.06}, {{100, 0}, 5}}, {0, 4});
    double apart = 0;
    for (double x = 0; x <= 100; x += 0.5) apart = std::max(apart, std::abs(passing.sample({x, 2}).height - blend.sample({x, 2}).height));
    near("a passing stake does not disturb the change", apart, 0);

    // A jump: level run-up, curved foot, sharp lip, then a drop.
    const auto jump = [](double foot, double lip) {
        return RoadProfile({{{0, 0}, 10}, {{20, 0}, 10, 0, 0, 1, foot, foot}, {{40, 0}, 13, 0, 0, 1, lip, lip}, {{50, 0}, 10}}, {0, 4});
    };
    const auto climb = [](const RoadProfile& r, double x) { return (r.sample({x + 0.01, 0}).height - r.sample({x - 0.01, 0}).height) / 0.02; };
    const RoadProfile plain = jump(0, 0), kicker = jump(1, 0), roller = jump(1, 1);
    near("no curve: plain straight climb", plain.sample({30, 0}).height, 11.5);
    near("no curve: nothing to shape", plain.has_hills(), 0);
    near("jump: run-up stays level", kicker.sample({12, 0}).height, 10);
    near("jump: ramp leaves the foot level", climb(kicker, 20.02), 0, 0.002);
    near("jump: lip is at its stake", kicker.sample({40, 0}).height, 13);
    near("jump: steepest at the lip, half again the plain climb", climb(kicker, 39.98), 0.225, 0.001);
    near("jump: far side of the lip is untouched", climb(kicker, 45), -0.3, 1e-6);
    near("roller: level over the top", climb(roller, 40), 0, 0.002);
    near("curve 200 at the foot: lip three times the plain climb", climb(jump(2, 0), 39.98), 0.45, 0.002);
    near("curve 200: still level at the foot", climb(jump(2, 0), 20.02), 0, 0.002);
    const RoadProfile face = jump(0, -2);
    near("curve -200 at the lip: steep face", climb(face, 39.98), 0.45, 0.002);
    near("curve -200: the foot turns level by itself", climb(face, 20.02), 0, 0.002);
    near("curve -200: lip is at its stake", face.sample({40, 0}).height, 13);
    near("curve -200: run-up untouched", face.sample({12, 0}).height, 10);
    near("curve -100: between", climb(jump(0, -1), 39.98) > 0.23 && climb(jump(0, -1), 39.98) < 0.44, 1);
    // The drawn shape: a jump face up to the top stake, then an easy roll down to a level run-out.
    const RoadProfile drawn({{{0, 0}, 10}, {{20, 0}, 13, 0, 0, 1, -2, 1}, {{50, 0}, 11, 0, 0, 1, 1, 1}, {{60, 0}, 11}}, {0, 4});
    near("two sides: the face is steep up to the top", climb(drawn, 19.98), 0.45, 0.002);
    near("two sides: level leaving the top", climb(drawn, 20.02), 0, 0.002);
    near("two sides: level coming into the run-out", climb(drawn, 49.98), 0, 0.002);
    near("two sides: half way down at the middle", drawn.sample({35, 0}).height, 12, 1e-6);
    double up_and_over = 0;
    for (double x = 20.05; x < 50; x += 0.1) up_and_over = std::max(up_and_over, climb(drawn, x));
    near("two sides: never climbs again on the way down", up_and_over <= 1e-9, 1);
    near("half a curve lies between", climb(jump(0.5, 0), 39.98) > 0.151 && climb(jump(0.5, 0), 39.98) < 0.224, 1);

    // Random roads: every stake on the centre line at its own height, and no kinks.
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> step(8, 45), bend_by(-1.75, 1.75), rise(-2, 2), any(0, 1);
    double off = 0, wrong_height = 0, kink = 0;
    double overshoot = 0, jumpy = 0;
    int missed = 0, total = 0, changed = 0;
    for (int n = 0; n < 3000; ++n) {
        std::vector<Stake> run{{{0, 0}, 10}};
        double heading = 0;
        for (int i = 0, count = 2 + int(any(rng) * 10); i < count; ++i) {
            run.push_back({run.back().at + Vec2{std::cos(heading), std::sin(heading)} * step(rng), run.back().height + rise(rng), 0, 0, 1, n % 2 ? std::floor(any(rng) * 41) / 10 - 2 : 0,
                           n % 2 ? std::floor(any(rng) * 41) / 10 - 2 : 0});
            heading += bend_by(rng);
        }
        const double radius = n % 3 == 0 ? 500 : 3 + any(rng) * 40;
        RoadProfile road(run, {radius, 4});
        const std::vector<Vec2> line = road.outline(0.05);
        for (size_t i = 2; i < line.size(); ++i) {
            const Vec2 a = line[i - 1] - line[i - 2], b = line[i] - line[i - 1];
            if (length(a) > 1e-6 && length(b) > 1e-6) kink = std::max(kink, std::abs(std::atan2(cross(a, b), dot(a, b))) - 0.06 / 0.5);
        }
        double low = 1e9, high = -1e9, before = road.sample(run[0].at).height;
        for (const Stake& s : run) low = std::min(low, s.height), high = std::max(high, s.height);
        for (double s = 0; s <= road.total_length(); s += 0.05) {
            double h = road.on_stake_line(s).height;
            const double straight = h;
            const bool shaped = road.hill_at(s, h);
            overshoot = std::max({overshoot, low - h, h - high});
            jumpy = std::max(jumpy, std::abs(h - before));
            if (n % 2 == 0 && (shaped || h != straight)) ++changed;
            before = h;
        }
        for (const Stake& s : run) {
            double d = 1e9;
            for (size_t i = 1; i < line.size(); ++i) {
                const Vec2 v = line[i] - line[i - 1];
                const double t = dot(v, v) > 0 ? std::clamp(dot(s.at - line[i - 1], v) / dot(v, v), 0.0, 1.0) : 0;
                d = std::min(d, length(s.at - (line[i - 1] + v * t)));
            }
            off = std::max(off, d);
            ++total;
            if (d > 0.01) ++missed;
            else wrong_height = std::max(wrong_height, std::abs(road.sample(s.at).height - s.height));
        }
    }
    std::printf("     %d stakes on random roads, worst miss %.4f m\n", total, off);
    near("random: stakes off the centre line", missed, 0);
    near("random: worst height error at a stake", wrong_height, 0, 0.01);
    near("random: hills never pass the highest or lowest stake", std::max(overshoot, 0.0), 0);
    near("random: no steps in the climb", jumpy < 0.12, 1);
    near("random: roads without curves unchanged", changed, 0);
    near("random: no kinks", std::max(kink, 0.0), 0);

    near("one stake: not a road", RoadProfile({{{0, 0}, 1}}, {}).valid(), 0);
    near("stacked stakes: no crash", RoadProfile({{{0, 0}, 1}, {{0, 0}, 1}, {{9, 0}, 1}}, {5}).total_length(), 9);
    near("hairpin: finite", std::isfinite(RoadProfile({{{0, 0}, 1}, {{9, 0}, 1}, {{0, 0}, 1}}, {5}).sample({4, 1}).height), 1);

    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
