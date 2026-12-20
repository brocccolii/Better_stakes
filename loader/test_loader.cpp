// A stand-in for the community mod loader, for testing on one exact game build.
// Loads mods\road_stakes\road_stakes.dll and nothing else; on any other build it only passes
// calls through to Windows' own version.dll.
#include "../third_party/modloader.h"
#include "call_hook.hpp"
#include <cstdarg>
#include <cstdio>
#include <string>

#define FORWARD(name) __pragma(comment(linker, "/export:" #name "=C:\\Windows\\System32\\version." #name))
FORWARD(GetFileVersionInfoA) FORWARD(GetFileVersionInfoByHandle) FORWARD(GetFileVersionInfoExA)
FORWARD(GetFileVersionInfoExW) FORWARD(GetFileVersionInfoSizeA) FORWARD(GetFileVersionInfoSizeExA)
FORWARD(GetFileVersionInfoSizeExW) FORWARD(GetFileVersionInfoSizeW) FORWARD(GetFileVersionInfoW)
FORWARD(VerFindFileA) FORWARD(VerFindFileW) FORWARD(VerInstallFileA) FORWARD(VerInstallFileW)
FORWARD(VerLanguageNameA) FORWARD(VerLanguageNameW) FORWARD(VerQueryValueA) FORWARD(VerQueryValueW)

static constexpr DWORD kTimestamp = 0x6b26da3e;  // Steam build 27535554
static constexpr uint32_t kIdText = 0x1dceffb;
static constexpr char kGameId[] = "8bc760ee0dcf";

static std::wstring folder;
static uint8_t* game;

static void Log(const char* mod, const char* fmt, ...) {
    FILE* f = _wfopen((folder + L"mods\\road_stakes\\test.log").c_str(), L"a");
    if (!f) return;
    std::fprintf(f, "%s: ", mod);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(f, fmt, args);
    va_end(args);
    std::fputc('\n', f);
    std::fclose(f);
}

static int Setting(const char*, const char* name, char* out, int n) {
    if (n > 0) out[0] = 0;
    FILE* f = _wfopen((folder + L"mod_configs\\road_stakes.ini").c_str(), L"r");
    if (!f) return 0;
    char line[256];
    const size_t len = std::strlen(name);
    int found = 0;
    while (!found && std::fgets(line, sizeof line, f)) {
        if (_strnicmp(line, name, len)) continue;
        const char* p = line + len;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p++ != '=') continue;
        while (*p == ' ' || *p == '\t') ++p;
        std::string value(p);
        value.erase(value.find_last_not_of(" \t\r\n") + 1);
        found = std::snprintf(out, n, "%s", value.c_str());
    }
    std::fclose(f);
    return found;
}

static int HookCall(const char* mod, uint32_t site, uint32_t target, void* fn, void** orig) {
    const bool ok = hook_call(game, site, target, fn, orig);
    Log(mod, "hook at +0x%X: %s", site, ok ? "in" : "refused");
    return ok;
}

static int Subscribe(const char*, int, void*) { return 0; }
static int NoKey(const char*, const char*) { return 0; }
static int NoKeyName(const char*, const char*, char* out, int n) { if (n > 0) out[0] = 0; return 0; }
static int NoSetSetting(const char*, const char*, const char*) { return 0; }
static void NoCard(const MLCard*) {}
static void NoToast(const char*) {}
static void NoFreeMouse(const char*, int) {}
static int NoImGui(MLImGui*) { return 0; }
static float NoticeBottom() { return 0; }
static uintptr_t NoControlled(uintptr_t) { return 0; }
static int NoPlayerPos(uintptr_t, double*) { return 0; }
static int NoMachineName(uintptr_t, char* out, int n) { if (n > 0) out[0] = 0; return 0; }
static int NoLuau(const char*, const char*, const char*, int (*)(void*)) { return 0; }
static int NoSession(int* player) { if (player) *player = 0; return 0; }
static int NoSimulator(uintptr_t, uintptr_t) { return -1; }

static MLApi api = {ML_API_VERSION, "test", nullptr, Log, Subscribe, NoKey, NoKey, NoKeyName, Setting, NoSetSetting,
                    NoCard, NoToast, NoFreeMouse, NoImGui, NoticeBottom, NoControlled, NoPlayerPos, NoMachineName,
                    HookCall, kGameId, "", "", 0, nullptr, NoLuau, NoSession, NoSimulator};

extern "C" __declspec(dllexport) const MLApi* ModLoaderApi(int version) {
    return game && version <= ML_API_VERSION ? &api : nullptr;
}

static bool known_game(uint8_t* base) {
    const auto* dos = (const IMAGE_DOS_HEADER*)base;
    const auto* nt = (const IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    return nt->FileHeader.TimeDateStamp == kTimestamp && nt->OptionalHeader.SizeOfImage > kIdText + sizeof kGameId &&
           !std::memcmp(base + kIdText, kGameId, sizeof kGameId - 1);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return TRUE;
    folder.assign(path, n);
    folder.erase(folder.find_last_of(L"\\/") + 1);

    DeleteFileW((folder + L"mods\\road_stakes\\test.log").c_str());
    uint8_t* base = (uint8_t*)GetModuleHandleW(nullptr);
    if (!known_game(base)) {
        Log("test loader", "off: this is not game build %s", kGameId);
        return TRUE;
    }
    game = api.game = base;
    if (!LoadLibraryW((folder + L"mods\\road_stakes\\road_stakes.dll").c_str()))
        Log("test loader", "road_stakes.dll did not load, error %lu", GetLastError());
    return TRUE;
}
