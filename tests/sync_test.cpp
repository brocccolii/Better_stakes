// The sharing of slopes between players, with Steam and the other player stood in for.
#include "../src/sync.hpp"
#include <cstdio>
#include <cstring>
#include <deque>
#include <windows.h>

using namespace stakes;

static int failures;
static void check(const char* what, bool ok, double got = 0) {
    failures += !ok;
    std::printf("%s %s (%.4f)\n", ok ? "ok  " : "FAIL", what, got);
}

struct Wire { uint64_t from, to; std::vector<uint8_t> data; };
static std::deque<Wire> wire;
static std::vector<uint64_t> accepted;
static uint64_t me;
static stakes::sync::Session* cur;  // the session of the player being played
static bool fake_send(uint64_t to, const void* data, uint32_t size) {
    wire.push_back({me, to, {(const uint8_t*)data, (const uint8_t*)data + size}});
    return true;
}
static bool fake_receive(uint64_t& from, std::vector<uint8_t>& data) {
    for (auto it = wire.begin(); it != wire.end(); ++it)
        if (it->to == me) {
            from = it->from;
            data = it->data;
            wire.erase(it);
            return true;
        }
    return false;
}
static void fake_accept(uint64_t from) { accepted.push_back(from); }

// Each player is a book of slopes; switching who "me" is lets one process play both.
struct Player {
    uint64_t id;
    SlopeBook book;
    int changes = 0;
    std::vector<std::string> notes;
    sync::Session session{&book, {fake_send, fake_receive, fake_accept}, [this] { ++changes; },
                          [this](const std::string& text) { notes.push_back(text); }};
    sync::Session* become() {
        me = id;
        return cur = &session;
    }
};

static std::vector<StickKey> road() {
    return {{3, 1, 0, 0}, {3, 2, 40, 0}, {3, 3, 40, 40}};
}

int main() {
    std::vector<Record> sample{{{3, 7, 1.5f, -2.25f}, {true, 12.5, 40, -150, 80}, {0.6, 0.8}, 1234567890123ull}};
    std::vector<Record> back;
    const std::vector<uint8_t> bytes = sync::encode(sample);
    check("encode then decode gives the same", sync::decode(bytes.data(), bytes.size(), back) && back.size() == 1 &&
          back[0].key.id == 7 && back[0].key.x == 1.5f && back[0].slope.crown && back[0].slope.percent == 12.5 &&
          back[0].slope.curve_before == -150 && back[0].slope.curve_after == 80 && back[0].stamp == 1234567890123ull);
    std::vector<uint8_t> bad = bytes;
    bad[0] = 'X';
    check("wrong start is refused", !sync::decode(bad.data(), bad.size(), back));
    check("cut short is refused", !sync::decode(bytes.data(), bytes.size() - 1, back));
    bad = bytes;
    std::memcpy(bad.data() + 8, "\x09\x00\x00\x00", 4);  // group 9
    check("a group past 7 is dropped", sync::decode(bad.data(), bad.size(), back) && back.empty());

    DeleteFileW(L"build\\sync_a.txt");
    DeleteFileW(L"build\\sync_b.txt");
    Player a{111}, b{222};
    a.book.open(L"build\\sync_a.txt");
    b.book.open(L"build\\sync_b.txt");

    // Both games link to each other, as the game's own Steam links do.
    a.become()->linked(uint32_t(b.id % 1000), b.id, 0);
    b.become()->linked(uint32_t(a.id % 1000), a.id, 0);

    // A sets a stick: B takes it.
    a.become();
    std::vector<Slope> set(3);
    set[1] = {false, 8, 100, -200, 100};
    std::vector<Record> changed;
    a.book.write(road(), set, &changed);
    cur->share(changed);
    check("a change goes out to the other player", wire.size() == 1 && wire.front().to == b.id, double(wire.size()));
    b.become();
    cur->tick(1);
    const Slope got = b.book.read(road(), {})[1];
    check("the other player takes it", got == set[1] && b.changes == 1, got.curve_before);
    check("and saves it", [] { SlopeBook again; again.open(L"build\\sync_b.txt"); return again.read(road(), {})[1].percent == 8; }());

    // Both set the same stick; the newer wins on both sides.
    std::vector<Slope> mine(3), theirs(3);
    mine[1] = {false, 3, 100, 0, 0};
    theirs[1] = {false, -6, 100, 0, 0};
    a.become();
    changed.clear();
    a.book.write(road(), mine, &changed);
    std::vector<Record> from_a = changed;
    Sleep(5);
    b.become();
    changed.clear();
    b.book.write(road(), theirs, &changed);
    cur->share(changed);
    a.become();
    cur->share(from_a);
    cur->tick(2);
    b.become();
    cur->tick(2);
    check("the newer change wins for the one who made the older", a.book.read(road(), {})[1].percent == -6, a.book.read(road(), {})[1].percent);
    check("and stays for the one who made it", b.book.read(road(), {})[1].percent == -6, b.book.read(road(), {})[1].percent);

    // Someone the game is not linked to is ignored.
    b.become();
    const int before = b.changes;
    wire.push_back({999, b.id, sync::encode({{{3, 2, 40, 0}, {false, 50, 100, 0, 0}, {1, 0}, ~0ull >> 1}})});
    cur->tick(3);
    check("a stranger's message changes nothing", b.book.read(road(), {})[1].percent == -6 && b.changes == before);

    // Steam asks to open a session: only for linked players, even if Steam asks first.
    accepted.clear();
    cur->session_asked(a.id);
    cur->session_asked(555);
    check("a linked player is taken at once", accepted.size() == 1 && accepted[0] == a.id);
    cur->tick(4);
    check("a stranger is never taken", accepted.size() == 1);
    cur->linked(uint32_t(555 % 1000), 555, 5);
    cur->tick(6);
    check("a session asked before the game's link is taken once the link is there", accepted.size() == 2 && accepted[1] == 555);

    // A player joins: they get everything, twice in case one send is lost, then no more.
    Player c{333};
    DeleteFileW(L"build\\sync_c.txt");
    c.book.open(L"build\\sync_c.txt");
    a.become();
    wire.clear();
    cur->linked(uint32_t(c.id % 1000), c.id, 1000);
    cur->tick(2500);
    cur->tick(3000);
    const auto to_c = [&] { size_t n = 0; for (const Wire& w : wire) n += w.to == c.id; return n; };
    const size_t first = to_c();
    cur->tick(11500);
    cur->tick(60000);
    check("a joiner gets everything twice", first == 1 && to_c() == 2, double(to_c()));
    c.become()->linked(uint32_t(a.id % 1000), a.id, 1000);
    cur->tick(1001);
    check("and has the road's slopes", c.book.read(road(), {})[1].percent == -6, c.book.read(road(), {})[1].percent);

    // A player who leaves gets nothing more.
    a.become();
    cur->closed(uint32_t(c.id % 1000));
    wire.clear();
    cur->share(changed);
    for (const Wire& w : wire) check("nothing goes to a player who left", w.to != c.id);

    // A file from 0.7 has no stamps, so anything sent wins over it.
    FILE* f = std::fopen("build\\sync_old.txt", "w");
    std::fprintf(f, "3 2 %a %a 1.000000 0.000000 tilt 9.000 100 0 0\n", 40.0, 0.0);
    std::fclose(f);
    SlopeBook old;
    old.open(L"build\\sync_old.txt");
    old.merge({{{3, 2, 40, 0}, {false, 4, 100, 0, 0}, {1, 0}, 1}});
    check("an unstamped 0.7 stick takes any sent change", old.read(road(), {})[1].percent == 4);

    // A huge road goes out in pieces that each fit.
    std::vector<Record> many(20000, sample[0]);
    for (size_t i = 0; i < many.size(); ++i) many[i].key.id = unsigned(i);
    a.become();
    wire.clear();
    cur->linked(uint32_t(c.id % 1000), c.id, 0);
    cur->share(many);
    size_t pieces = 0, total = 0;
    for (const Wire& w : wire)
        if (w.to == c.id && sync::decode(w.data.data(), w.data.size(), back)) ++pieces, total += back.size();
    check("20000 sticks go out in pieces under 512 KB", pieces == 3 && total == 20000, double(pieces));

    // What the log says, for finding out why sharing did not work.
    bool linked_note = false, stranger_note = false;
    for (const std::string& n : b.notes) {
        linked_note = linked_note || n == "player ...111 linked: sharing slopes with them";
        stranger_note = stranger_note || n.find("dropped a message from player ...999") != std::string::npos;
    }
    for (const std::string& n : b.notes) std::printf("     log: %s\n", n.c_str());
    check("the log notes the link and the stranger", linked_note && stranger_note);
    Player d{1234567890123456789ull};
    d.become()->linked(1, 9876543210987654321ull, 0);
    check("a long Steam ID is cut to its last four digits", d.notes.size() == 1 && d.notes[0] == "player ...4321 linked: sharing slopes with them",
          double(d.notes.size()));

    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
