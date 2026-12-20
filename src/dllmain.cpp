#include "hooks.hpp"

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, LPVOID) {
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    const MLApi* api = MLBind();
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!api || !n || n >= MAX_PATH) return TRUE;
    std::wstring folder(path, n);
    folder.erase(folder.find_last_of(L"\\/") + 1);
    stakes::install(api, folder + L"mod_configs\\road_stakes_slopes.txt");
    return TRUE;
}
