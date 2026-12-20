#include "sync.hpp"
#include <cstring>
#include <map>
#include <set>
#include <windows.h>

namespace stakes::sync {
namespace {

constexpr int kChannel = 0x5253;  // "RS": the game sends nothing through the message API
constexpr uint8_t kMagic[4] = {'R', 'S', 'K', 1};
constexpr size_t kRecordSize = 49, kMostRecords = 8000;
constexpr uint64_t kResendAfter[] = {2000, 10000};  // full sends to a new player, in case one is lost

// Steam's own layouts (steamnetworkingtypes.h).
struct Identity { int type; int size; uint8_t data[128]; };
static_assert(sizeof(Identity) == 136);
struct Message {
    void* data;
    int size;
    uint32_t connection;
    Identity peer;
    int64_t user_data, received_at, number;
    void* free_data;
    void* release;
    int channel;
};
using ConnectFn = uint32_t (*)(void* self, const Identity* remote, int port, int options, const void* config);
using AcceptFn = int (*)(void* self, uint32_t connection);
using CloseFn = bool (*)(void* self, uint32_t connection, int reason, const char* debug, bool linger);
using InfoFn = bool (*)(void* self, uint32_t connection, void* info);
using RunFn = void (*)(void* self);
using SessionFn = void (*)(const Identity* remote);

Session* session;  // the mod's own, once installed

ConnectFn game_connect;
AcceptFn game_accept;
CloseFn game_close;
RunFn game_run;
HMODULE steam_dll;
void* messages;  // ISteamNetworkingMessages

template <class T> void put(std::vector<uint8_t>& out, T v) {
    const auto* p = (const uint8_t*)&v;
    out.insert(out.end(), p, p + sizeof v);
}
template <class T> T take(const uint8_t*& p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    p += sizeof v;
    return v;
}

uint64_t now() { return GetTickCount64(); }

// Players in the log: the last four digits of their Steam ID are enough to tell them apart.
std::string who(uint64_t peer) {
    const std::string id = std::to_string(peer);
    return "player ..." + id.substr(id.size() > 4 ? id.size() - 4 : 0);
}

uint64_t steam_id(const Identity& id) {
    using GetFn = uint64_t (*)(const Identity*);
    static auto get = (GetFn)GetProcAddress(steam_dll, "SteamAPI_SteamNetworkingIdentity_GetSteamID64");
    return get ? get(&id) : 0;
}

void* messages_api() {
    if (!messages) {
        using MakeFn = void* (*)();
        if (auto make = (MakeFn)GetProcAddress(steam_dll, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002")) messages = make();
    }
    return messages;
}

Identity identity_of(uint64_t peer) {
    Identity id{};
    using SetFn = void (*)(Identity*, uint64_t);
    static auto set = (SetFn)GetProcAddress(steam_dll, "SteamAPI_SteamNetworkingIdentity_SetSteamID64");
    if (set) set(&id, peer);
    return id;
}

bool steam_send(uint64_t to, const void* data, uint32_t size) {
    using SendFn = int (*)(void*, const Identity*, const void*, uint32_t, int, int);
    static auto send = (SendFn)GetProcAddress(steam_dll, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser");
    void* api = messages_api();
    const Identity id = identity_of(to);
    constexpr int kReliable = 8, kAutoRestartBrokenSession = 32;
    return api && send && send(api, &id, data, size, kReliable | kAutoRestartBrokenSession, kChannel) == 1;
}

bool steam_receive(uint64_t& from, std::vector<uint8_t>& data) {
    using ReceiveFn = int (*)(void*, int, Message**, int);
    using ReleaseFn = void (*)(Message*);
    static auto receive = (ReceiveFn)GetProcAddress(steam_dll, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel");
    static auto release = (ReleaseFn)GetProcAddress(steam_dll, "SteamAPI_SteamNetworkingMessage_t_Release");
    void* api = messages_api();
    Message* m = nullptr;
    if (!api || !receive || !release || receive(api, kChannel, &m, 1) != 1 || !m) return false;
    from = steam_id(m->peer);
    data.assign((const uint8_t*)m->data, (const uint8_t*)m->data + std::max(m->size, 0));
    release(m);
    return true;
}

void steam_accept(uint64_t from) {
    using AcceptSessionFn = bool (*)(void*, const Identity*);
    static auto accept = (AcceptSessionFn)GetProcAddress(steam_dll, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser");
    const Identity id = identity_of(from);
    if (void* api = messages_api(); api && accept) accept(api, &id);
}

// Steam asks whether to take messages from a player. Only players the game itself linked to.
void session_request(const Identity* remote) {
    if (session) session->session_asked(steam_id(*remote));
}

uint32_t connect_hook(void* self, const Identity* remote, int port, int options, const void* config) {
    const uint32_t connection = game_connect(self, remote, port, options, config);
    if (connection && remote && session) session->linked(connection, steam_id(*remote), now());
    return connection;
}

int accept_hook(void* self, uint32_t connection) {
    const int result = game_accept(self, connection);
    using InfoFnPtr = InfoFn;
    static auto info = (InfoFnPtr)GetProcAddress(steam_dll, "SteamAPI_ISteamNetworkingSockets_GetConnectionInfo");
    alignas(8) uint8_t buffer[2048] = {};  // SteamNetConnectionInfo_t starts with the remote identity
    if (result == 1 && info && session && info(self, connection, buffer))
        session->linked(connection, steam_id(*(const Identity*)buffer), now());
    return result;
}

bool close_hook(void* self, uint32_t connection, int reason, const char* debug, bool linger) {
    if (session) session->closed(connection);
    return game_close(self, connection, reason, debug, linger);
}

void run_hook(void* self) {
    game_run(self);
    static bool ready;
    if (!ready) {  // Steam is running by now, which it is not while the game loads the mod
        ready = true;
        using SetPtrFn = bool (*)(void*, int, void*);
        using UtilsFn = void* (*)();
        auto utils = (UtilsFn)GetProcAddress(steam_dll, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
        auto set = (SetPtrFn)GetProcAddress(steam_dll, "SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValuePtr");
        constexpr int kMessagesSessionRequest = 204;
        const bool listening = utils && set && set(utils(), kMessagesSessionRequest, (void*)&session_request);
        if (session) session->note(listening && messages_api() ? "Steam's message API is ready for sharing slopes"
                                                               : "Steam's message API is missing: slopes will not be shared");
    }
    try {
        if (session) session->tick(now());
    } catch (...) {
    }
}

bool patch_import(uint8_t* exe, const char* name, void* fn, void** original) {
    const auto* nt = (const IMAGE_NT_HEADERS64*)(exe + ((const IMAGE_DOS_HEADER*)exe)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* d = (const IMAGE_IMPORT_DESCRIPTOR*)(exe + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp((const char*)exe + d->Name, "steam_api64.dll")) continue;
        auto* names = (const uint64_t*)(exe + d->OriginalFirstThunk);
        auto* slots = (uint64_t*)(exe + d->FirstThunk);
        for (; *names; ++names, ++slots) {
            if (*names >> 63 || std::strcmp((const char*)exe + *names + 2, name)) continue;
            DWORD old;
            if (!VirtualProtect(slots, 8, PAGE_READWRITE, &old)) return false;
            *original = (void*)*slots;
            *slots = (uint64_t)fn;
            VirtualProtect(slots, 8, old, &old);
            return *original != nullptr;
        }
    }
    return false;
}

}  // namespace

std::vector<uint8_t> encode(const std::vector<Record>& records) {
    std::vector<uint8_t> out(kMagic, kMagic + 4);
    put<uint32_t>(out, uint32_t(records.size()));
    for (const Record& r : records) {
        put<int32_t>(out, r.key.group);
        put<uint32_t>(out, r.key.id);
        put<float>(out, r.key.x);
        put<float>(out, r.key.z);
        put<float>(out, float(r.heading.x));
        put<float>(out, float(r.heading.z));
        put<uint8_t>(out, r.slope.crown);
        put<float>(out, float(r.slope.percent));
        put<float>(out, float(r.slope.smooth));
        put<float>(out, float(r.slope.curve_before));
        put<float>(out, float(r.slope.curve_after));
        put<uint64_t>(out, r.stamp);
    }
    return out;
}

bool decode(const uint8_t* data, size_t size, std::vector<Record>& records) {
    records.clear();
    if (size < 8 || std::memcmp(data, kMagic, 4)) return false;
    const uint8_t* p = data + 4;
    const uint32_t count = take<uint32_t>(p);
    if (count > kMostRecords || size != 8 + size_t(count) * kRecordSize) return false;
    for (uint32_t i = 0; i < count; ++i) {
        Record r;
        r.key.group = take<int32_t>(p);
        r.key.id = take<uint32_t>(p);
        r.key.x = take<float>(p);
        r.key.z = take<float>(p);
        r.heading.x = take<float>(p);
        r.heading.z = take<float>(p);
        r.slope.crown = take<uint8_t>(p) != 0;
        r.slope.percent = take<float>(p);
        r.slope.smooth = take<float>(p);
        r.slope.curve_before = take<float>(p);
        r.slope.curve_after = take<float>(p);
        r.stamp = take<uint64_t>(p);
        const double values[] = {r.key.x, r.key.z, r.heading.x, r.heading.z, r.slope.percent, r.slope.smooth,
                                 r.slope.curve_before, r.slope.curve_after};
        bool finite = r.key.group >= 0 && r.key.group < 8;
        for (double v : values) finite = finite && std::isfinite(v);
        if (finite) records.push_back(r);
    }
    return true;
}

void Session::send_to(uint64_t peer, const std::vector<Record>& records) {
    size_t at = 0;
    do {
        const size_t end = std::min(records.size(), at + kMostRecords);
        const std::vector<uint8_t> data = encode({records.begin() + at, records.begin() + end});
        steam_.send(peer, data.data(), uint32_t(data.size()));
        at = end;
    } while (at < records.size());
}

void Session::linked(uint32_t connection, uint64_t peer, uint64_t now_ms) {
    if (!peer) return;
    bool fresh;
    {
        std::lock_guard<std::mutex> hold(lock_);
        links_[connection] = peer;
        fresh = !linked_at_.count(peer);
        if (fresh) linked_at_[peer] = now_ms, resends_[peer] = 0;
    }
    if (fresh) note(who(peer) + " linked: sharing slopes with them");
}

void Session::closed(uint32_t connection) {
    std::lock_guard<std::mutex> hold(lock_);
    const auto found = links_.find(connection);
    if (found == links_.end()) return;
    const uint64_t peer = found->second;
    links_.erase(found);
    for (const auto& [c, p] : links_)
        if (p == peer) return;  // still linked another way
    linked_at_.erase(peer);
    resends_.erase(peer);
    asked_.erase(peer);
    note(who(peer) + " left");
}

void Session::session_asked(uint64_t peer) {
    bool known;
    {
        std::lock_guard<std::mutex> hold(lock_);
        known = linked_at_.count(peer) != 0;
        if (!known) asked_.insert(peer);  // the game's link may follow a moment later
    }
    if (known) steam_.accept(peer), note("taking slopes from " + who(peer));
    else note(who(peer) + " asked to send slopes before the game linked to them: waiting for the link");
}

void Session::tick(uint64_t now_ms) {
    std::vector<uint64_t> due, accept;
    {
        std::lock_guard<std::mutex> hold(lock_);
        for (auto& [peer, at] : linked_at_) {
            int& done = resends_[peer];
            if (done < 2 && now_ms >= at + kResendAfter[done]) due.push_back(peer), ++done;
        }
        for (auto it = asked_.begin(); it != asked_.end();)
            if (linked_at_.count(*it)) accept.push_back(*it), it = asked_.erase(it);
            else ++it;
    }
    for (uint64_t peer : accept) steam_.accept(peer), note("taking slopes from " + who(peer));
    if (!due.empty()) {
        const std::vector<Record> everything = book_->all();
        for (uint64_t peer : due) {
            send_to(peer, everything);
            note("sent all " + std::to_string(everything.size()) + " saved sticks to " + who(peer));
        }
    }

    size_t taken = 0;
    uint64_t from;
    std::vector<uint8_t> data;
    std::vector<Record> records;
    for (int n = 0; n < 64 && steam_.receive(from, data); ++n) {
        bool known;
        {
            std::lock_guard<std::mutex> hold(lock_);
            known = linked_at_.count(from) != 0;
        }
        if (!known) {
            std::lock_guard<std::mutex> hold(lock_);
            if (!strangers_.insert(from).second) continue;
        }
        if (!known) note("dropped a message from " + who(from) + ", who the game has not linked to");
        else if (!decode(data.data(), data.size(), records)) note("dropped an unreadable message from " + who(from));
        else {
            const size_t now_taken = book_->merge(records);
            taken += now_taken;
            if (records.size() > 1) note("took " + std::to_string(now_taken) + " of " + std::to_string(records.size()) +
                                         " sticks from " + who(from));
        }
    }
    if (taken && changed_) changed_();
    taken_ += taken;
    if (now_ms >= summary_at_ + 30000) {
        if (shared_ || taken_)
            note("last 30 s: shared " + std::to_string(shared_) + " stick changes, took " + std::to_string(taken_));
        shared_ = taken_ = 0;
        summary_at_ = now_ms;
    }
}

void Session::share(const std::vector<Record>& records) {
    if (records.empty()) return;
    std::vector<uint64_t> peers;
    {
        std::lock_guard<std::mutex> hold(lock_);
        for (const auto& [peer, at] : linked_at_) peers.push_back(peer);
    }
    for (uint64_t peer : peers) send_to(peer, records);
    if (!peers.empty()) shared_ += records.size();
}

void share(const std::vector<Record>& records) {
    if (session) session->share(records);
}

bool install(uint8_t* game, SlopeBook* slopes, std::function<void()> changed, std::function<void(const std::string&)> log) {
    steam_dll = GetModuleHandleW(L"steam_api64.dll");
    if (!steam_dll || session) return false;
    session = new Session(slopes, {steam_send, steam_receive, steam_accept}, std::move(changed), std::move(log));  // lives as long as the game
    return patch_import(game, "SteamAPI_ISteamNetworkingSockets_RunCallbacks", (void*)&run_hook, (void**)&game_run) &&
           patch_import(game, "SteamAPI_ISteamNetworkingSockets_ConnectP2P", (void*)&connect_hook, (void**)&game_connect) &&
           patch_import(game, "SteamAPI_ISteamNetworkingSockets_AcceptConnection", (void*)&accept_hook, (void**)&game_accept) &&
           patch_import(game, "SteamAPI_ISteamNetworkingSockets_CloseConnection", (void*)&close_hook, (void**)&game_close);
}

}  // namespace stakes::sync
