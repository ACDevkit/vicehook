// Shared by ViceHook's loaders (xinput1_4.cpp, proxy.cpp): loads ViceHook.dll from the mods folder, as
// loader/LOADER.md says. Included inside an unnamed namespace that has g_self, the loader's own module.
std::wstring folderOf(const std::wstring& path) {
    size_t cut = path.find_last_of(L"\\/");
    return cut == std::wstring::npos ? std::wstring() : path.substr(0, cut);
}

bool isFile(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

DWORD WINAPI loadViceHook(void*) {
    if (GetModuleHandleW(L"ViceHook.dll")) return 0;  // already loaded some other way
    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(g_self, self, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return 0;
    wchar_t executable[MAX_PATH];
    n = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return 0;
    const wchar_t* name = wcsrchr(executable, L'\\');
    const bool vodka = _wcsicmp(name ? name + 1 : executable, L"vodka.exe") == 0;
    const std::wstring here = folderOf(self);
    std::wstring mods = here + L"\\mods";
    const std::wstring parent = folderOf(here);
    if (!vodka && !parent.empty() && isFile(parent + L"\\mods\\ViceHook.dll"))
        mods = parent + L"\\mods";
    const std::wstring dll = mods + L"\\ViceHook.dll";
    if (!isFile(dll)) return 0;  // no ViceHook: XInput only
    HMODULE vh = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    DWORD err = vh ? 0 : GetLastError();
    if (FILE* f = _wfsopen((mods + L"\\ViceHookLoader.log").c_str(), L"w", _SH_DENYNO)) {
        if (vh) fwprintf(f, L"loaded %ls into %ls\n", dll.c_str(), self);
        else fwprintf(f, L"could not load %ls (error %lu)\n", dll.c_str(), err);
        fclose(f);
    }
    return 0;
}

