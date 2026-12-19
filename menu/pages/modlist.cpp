// ViceMenu: Main > Mods, every Lua mod and .asi plugin with a page each (switch, version, time per frame, errors,
// settings, a newer version, remove), the data mods the installer put here, and installing a zip without leaving the
// game. Included by menu.cpp after pages/mods.cpp and built as part of it.
//
// What a zip may hold is checked first (menu/modlist.h, the installer's rules), then it is taken apart into a folder
// beside ViceMenu.asi: by ViceMenu's own zip reader (menu/zipread.h), else Windows' tar.exe for a zip that reader
// can't read (ZIP64, another packing method). Wine and Proton have no tar.exe (#78). A package with game data is left to install.bat: vicerpf rebuilds the game's
// files for it, which can't happen while the game has them open.

void saveSettings(bool now);

std::vector<std::string> g_luaOff;      // ViceMenu.ini [mods] off: the Lua mods switched off (folder names)
std::vector<int> g_modListSlots;        // the per-mod pages' g_pages indexes, reused; cleared by build()
std::map<std::string, bool> g_modListFlags;  // the On switches, by "lua:<folder>" or "asi:<file>": nodes never move
bool g_keepModsPage;                    // a reload asked from Mods: come back to it

// Work done on a worker thread (an install, a version check), told and acted on by the script thread.
std::mutex g_modJobLock;
std::vector<std::string> g_modJobNotes;
bool g_modJobLua, g_modJobPlugins;
std::atomic<int> g_modJobs{0};

void modNote(const std::string& s, bool lua = false, bool plugins = false) {
    std::lock_guard<std::mutex> l(g_modJobLock);
    g_modJobNotes.push_back(s);
    g_modJobLua |= lua, g_modJobPlugins |= plugins;
}

std::wstring modsDir() {
    std::wstring d = besideMe(L"x");
    return d.substr(0, d.size() - 2);
}

// PATH (a file or a whole folder) to the Recycle Bin, so a removal can be undone; true when it is gone.
bool toRecycleBin(const std::wstring& path, bool undo = true) {
    std::wstring from = path;
    from.push_back(L'\0');  // the list ends in two nulls
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = static_cast<FILEOP_FLAGS>((undo ? FOF_ALLOWUNDO : 0) | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI);
    SHFileOperationW(&op);
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
}

// Windows' tar.exe (System32, Windows 10 1803 and newer) with ARGS, hidden; its output into OUT. True when it exits 0.
bool runTar(const std::wstring& args, std::string* out) {
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring exe = std::wstring(sys) + L"\\tar.exe";
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = si.hStdError = wr;
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    PROCESS_INFORMATION pi{};
    const BOOL started = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!started) return CloseHandle(rd), false;
    char b[4096];
    DWORD n = 0;
    while (ReadFile(rd, b, sizeof(b), &n, nullptr) && n)
        if (out && out->size() < (4u << 20)) out->append(b, n);
    CloseHandle(rd);
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess), CloseHandle(pi.hThread);
    return code == 0;
}

// A file's SHA-256 in capitals, as install.ps1 records it ("" when it can't be read).
std::string sha256Of(const std::wstring& path) {
    std::string data;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char b[65536];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) data.append(b, n);
        fclose(f);
    } else {
        return "";
    }
    UCHAR hash[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), hash,
                   sizeof(hash)) != 0)
        return "";
    std::string hex;
    char two[3];
    for (UCHAR c : hash) snprintf(two, sizeof(two), "%02X", c), hex += two;
    return hex;
}

std::string jsonText(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out + "\"";
}

// Every file under FROM into TO (folders made), replacing files of the same name; others in TO are kept.
bool moveTree(const std::wstring& from, const std::wstring& to) {
    CreateDirectoryW(to.c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ok = moveTree(from + L"\\" + name, to + L"\\" + name) && ok;
        else ok = MoveFileExW((from + L"\\" + name).c_str(), (to + L"\\" + name).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) && ok;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

// Installs ZIP (a Lua mod zip, or a mod package without game data) into this mods folder: its Lua part to
// scripts\<id>\ (the files the mod saved there kept), its plugins beside ViceMenu.asi (a file they replace backed up in
// ViceHook-backup beside this folder), and a package's record in ViceHook-mods\<id>.json, as install.bat -Mod does,
// so install.bat -RemoveMod takes it out again. Says how it went with modNote. Any thread.
bool installZip(const std::wstring& zip) {
    std::string list, json, bytes, why;
    const std::string name = narrow(zip.substr(zip.find_last_of(L"\\/") + 1));
    if (FILE* f = _wfopen(zip.c_str(), L"rb")) {
        char b[65536];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) bytes.append(b, n);
        fclose(f);
    }
    std::vector<vm::ZipEntry> zipped;
    const bool ours = vm::zipEntries(bytes, &zipped, &why);
    std::vector<std::string> entries;
    for (const vm::ZipEntry& e : zipped) entries.push_back(e.name);
    if (!ours && !runTar(L"-tf \"" + zip + L"\"", &list))
        return modNote(name + ": not installed (" + why + "; tar.exe could not read it either)"), false;
    for (size_t at = 0; at < list.size();) {
        size_t nl = list.find('\n', at);
        std::string e = list.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        at = nl == std::string::npos ? list.size() : nl + 1;
        while (!e.empty() && (e.back() == '\r' || e.back() == ' ')) e.pop_back();
        if (!e.empty()) entries.push_back(e);
    }
    if (std::find(entries.begin(), entries.end(), "vicemod.json") != entries.end()) {
        if (!ours) runTar(L"-xOf \"" + zip + L"\" vicemod.json", &json);
        else for (const vm::ZipEntry& e : zipped)
            if (e.name == "vicemod.json" && !vm::zipRead(bytes, e, &json, &why)) return modNote(name + ": not installed (" + why + ")"), false;
    }
    const vm::ZipPlan plan = vm::planZip(entries, json);
    if (!plan.ok) return modNote(name + ": not installed (" + plan.why + ")"), false;
    if (plan.data) return modNote(name + ": it changes game data: install it with install.bat -Mod, with the game closed"), false;
    const std::wstring dir = modsDir(), tmp = dir + L"\\ViceHook-install-tmp";
    toRecycleBin(tmp, false);
    CreateDirectoryW(tmp.c_str(), nullptr);
    bool ok = true;
    if (!ours) ok = runTar(L"-xf \"" + zip + L"\" -C \"" + tmp + L"\"", nullptr);
    for (const vm::ZipEntry& e : zipped) {  // planZip has checked every name: no "..", no drive, no leading '/'
        if (!ok || e.name.empty() || e.name.back() == '/') continue;
        std::string data;
        if (!vm::zipRead(bytes, e, &data, &why)) {
            toRecycleBin(tmp, false);
            return modNote(name + ": not installed (" + why + ")"), false;
        }
        std::wstring out = tmp;
        for (size_t a = 0; a < e.name.size();) {  // each folder on the way, then the file
            const size_t b = e.name.find('/', a);
            const std::string part = e.name.substr(a, b == std::string::npos ? std::string::npos : b - a);
            std::wstring w(part.size(), L'\0');  // UTF-8, as zips name their files
            w.resize(MultiByteToWideChar(CP_UTF8, 0, part.data(), static_cast<int>(part.size()), &w[0], static_cast<int>(w.size())));
            out += L"\\" + w;
            if (b == std::string::npos) break;
            CreateDirectoryW(out.c_str(), nullptr);
            a = b + 1;
        }
        FILE* f = _wfopen(out.c_str(), L"wb");
        ok = f && fwrite(data.data(), 1, data.size(), f) == data.size();
        if (f) ok = fclose(f) == 0 && ok;
    }
    std::string record;
    if (ok && plan.scripts) {
        CreateDirectoryW((dir + L"\\scripts").c_str(), nullptr);
        const std::wstring id = std::wstring(plan.id.begin(), plan.id.end());
        ok = moveTree(tmp + L"\\scripts\\" + id, dir + L"\\scripts\\" + id);
    }
    for (const std::string& a : plan.asi) {
        if (!ok) break;
        const std::wstring w(a.begin(), a.end()), to = dir + L"\\" + w;
        if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) {
            const std::wstring bak = dir.substr(0, dir.find_last_of(L"\\/")) + L"\\ViceHook-backup";
            CreateDirectoryW(bak.c_str(), nullptr);
            CopyFileW(to.c_str(), (bak + L"\\" + w + L"." + std::to_wstring(GetTickCount64()) + L".bak").c_str(), FALSE);
        }
        ok = MoveFileExW((tmp + L"\\asi\\" + w).c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
        record += std::string(record.empty() ? "" : ",") + "{\"file\":" + jsonText(a) + ",\"sha256\":\"" + sha256Of(to) + "\"}";
    }
    toRecycleBin(tmp, false);
    if (!ok) return modNote(name + ": not all of it was installed (a file in use?)", plan.scripts, !plan.asi.empty()), false;
    if (plan.package) {
        CreateDirectoryW((dir + L"\\ViceHook-mods").c_str(), nullptr);
        const std::wstring rec = dir + L"\\ViceHook-mods\\" + std::wstring(plan.id.begin(), plan.id.end()) + L".json";
        if (FILE* f = _wfopen(rec.c_str(), L"wb")) {
            fprintf(f, "{\"id\":%s,\"name\":%s,\"version\":%s,\"asi\":[%s],\"scripts\":%s,\"data\":null}\n", jsonText(plan.id).c_str(),
                    jsonText(plan.name).c_str(), jsonText(plan.version).c_str(), record.c_str(), plan.scripts ? "true" : "false");
            fclose(f);
        }
    }
    modNote(plan.name + (plan.version.empty() ? "" : " " + plan.version) + " installed", plan.scripts, !plan.asi.empty());
    return true;
}

DWORD WINAPI installThread(void* p) {
    std::unique_ptr<std::wstring> zip(static_cast<std::wstring*>(p));
    installZip(*zip);
    g_modJobs--;
    return 0;
}

// The latest release of REPO (owner/name on GitHub) against VERSION, told with modNote. Asked only when the player
// picks Check: one HTTPS request each, as ViceHook's own update check.
struct VersionAsk { std::string name, repo, version; };
DWORD WINAPI versionThread(void* p) {
    std::unique_ptr<VersionAsk> ask(static_cast<VersionAsk*>(p));
    std::string body;
    const std::wstring path = L"/repos/" + std::wstring(ask->repo.begin(), ask->repo.end()) + L"/releases/latest";
    HINTERNET s = WinHttpOpen(L"ViceHook", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    HINTERNET c = s ? WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                    : nullptr;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), nullptr, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
        char b[4096];
        DWORD n = 0;
        while (body.size() < (256u << 10) && WinHttpReadData(r, b, sizeof(b), &n) && n) body.append(b, n);
    }
    for (HINTERNET h : {r, c, s})
        if (h) WinHttpCloseHandle(h);
    const uint32_t latest = vm::versionIn(vm::jsonField(body, "tag_name")), mine = vm::versionIn(ask->version);
    char v[16];
    snprintf(v, sizeof(v), "%u.%u.%u", latest >> 16, (latest >> 8) & 0xFF, latest & 0xFF);
    if (!latest) modNote(ask->name + ": no answer from github.com/" + ask->repo);
    else if (latest > mine) modNote(ask->name + " " + v + " is out (this is " + ask->version + "): github.com/" + ask->repo + "/releases");
    else modNote(ask->name + " " + ask->version + " is the latest");
    g_modJobs--;
    return 0;
}

bool plainRepo(const std::string& r) {  // owner/name: what goes in the request's path
    const size_t slash = r.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= r.size() || r.find('/', slash + 1) != std::string::npos) return false;
    for (char c : r)
        if (!isalnum(static_cast<unsigned char>(c)) && !strchr("-_./", c)) return false;
    return r.find("..") == std::string::npos;
}

void checkVersion(const lh::Mod& m) {
    if (!plainRepo(m.repo)) return notifyf("%s names no GitHub repo to check (manifest.ini repo = owner/name)", m.name.c_str());
    g_modJobs++;
    if (HANDLE t = CreateThread(nullptr, 0, versionThread, new VersionAsk{m.name, m.repo, m.version}, 0, nullptr)) CloseHandle(t);
    else g_modJobs--;
}

// The script thread: what the worker threads found, and the reloads they ask for.
void tickModJobs() {
    std::vector<std::string> notes;
    bool lua, plugins;
    {
        std::lock_guard<std::mutex> l(g_modJobLock);
        notes.swap(g_modJobNotes);
        lua = g_modJobLua, plugins = g_modJobPlugins;
        g_modJobLua = g_modJobPlugins = false;
    }
    for (auto& n : notes) notifyText(n, "Mods: " + n);
    if (lua) g_luaReload = g_keepModsPage = true;
    if (plugins)
        if (static auto reload = hookProc<decltype(::pluginsReload)>("pluginsReload")) reload();
    if (!notes.empty()) g_dirtyPages = true;
}

// The .asi plugins: those of the last load (getPluginInfo), then those switched off here (X.asi.off beside ViceMenu).
struct AsiEntry { std::string file; int index; uint32_t error; bool off; };
std::vector<AsiEntry> asiList() {
    static auto count = hookProc<decltype(::getPluginCount)>("getPluginCount");
    static auto pinfo = hookProc<decltype(::getPluginInfo)>("getPluginInfo");
    std::vector<AsiEntry> out;
    for (int i = 0, n = count && pinfo ? count() : 0; i < n; i++) {
        char name[MAX_PATH * 3] = {};
        uint32_t err = 0;
        if (pinfo(i, name, sizeof(name), &err) >= 0) out.push_back({name, i, err, false});
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(besideMe(L"*.asi.off").c_str(), &fd);
    for (BOOL more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileW(h, &fd)) {
        std::string f = narrow(fd.cFileName);
        out.push_back({f.substr(0, f.size() - 4), -1, 0, true});
    }
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    return out;
}

// The zips the player can install: in Downloads and beside ViceMenu.asi, newest first, at most 15.
std::vector<std::wstring> zipsToInstall() {
    std::vector<std::pair<uint64_t, std::wstring>> found;
    std::vector<std::wstring> dirs{modsDir()};
    PWSTR dl = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &dl) == S_OK) dirs.push_back(dl);
    CoTaskMemFree(dl);
    for (auto& d : dirs) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((d + L"\\*.zip").c_str(), &fd);
        for (BOOL more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileW(h, &fd))
            found.push_back({(static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime,
                             d + L"\\" + fd.cFileName});
        if (h != INVALID_HANDLE_VALUE) FindClose(h);
    }
    std::sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::vector<std::wstring> out;
    for (auto& f : found)
        if (out.size() < 15) out.push_back(f.second);
    return out;
}

// Switches the Lua mod FOLDER on or off (kept in ViceMenu.ini) and reloads the Lua mods.
void switchLuaMod(const std::string& folder, bool on) {
    g_luaOff.erase(std::remove(g_luaOff.begin(), g_luaOff.end(), folder), g_luaOff.end());
    if (!on) g_luaOff.push_back(folder);
    g_lua.setOff(g_luaOff);
    g_luaReload = g_keepModsPage = true;
    saveSettings(true);
}

int modListSlot(size_t i) {
    while (g_modListSlots.size() <= i) g_modListSlots.push_back(addPage(Page{}));
    return g_modListSlots[i];
}

void buildModList() {
    static auto ptime = hookProc<decltype(::getPluginTime)>("getPluginTime");
    static auto reload = hookProc<decltype(::pluginsReload)>("pluginsReload");
    Page& top = g_pages[MODLIST_P];
    top = {tr("Mods"), {}};
    top.items.push_back(link("Install from a zip", MODZIP_P));
    top.items.push_back(action("Check for newer versions", [] {
        int asked = 0;
        for (auto& m : g_lua.mods())
            if (plainRepo(m->repo)) checkVersion(*m), asked++;
        if (!asked) notify("No mod here names a GitHub repo (manifest.ini repo = owner/name)");
    }));
    size_t slot = 0;
    top.items.push_back(info("Lua mods"));
    auto& mods = g_lua.mods();
    for (size_t mi = 0; mi < mods.size(); mi++) {
        const lh::Mod& m = *mods[mi];
        const std::string folder = m.folder, label = m.version.empty() ? m.name : m.name + " " + m.version;
        char state[64];
        if (m.on) snprintf(state, sizeof(state), "%.2f ms", m.avgMs);
        else snprintf(state, sizeof(state), "%s", tr(m.switchedOff ? "off" : "error"));
        Page p{label, {}};
        bool& flag = g_modListFlags["lua:" + folder];
        flag = m.on || !m.switchedOff;
        p.items.push_back(toggle("On", &flag, [folder](bool v) { switchLuaMod(folder, v); }));
        if (m.on && !m.pages.empty() && m.pages[0].menu >= 0) p.items.push_back(link("Open its page", m.pages[0].menu));
        for (auto& pg : m.pages)
            if (pg.settings && pg.menu >= 0) p.items.push_back(link("Its settings", pg.menu));
        if (!m.version.empty()) p.items.push_back(info(trf("Version %s", m.version.c_str())));
        if (m.on) p.items.push_back(info(trf("Time per frame: %.2f ms, at most %.2f ms", m.avgMs, m.maxMs)));
        if (!m.on && !m.switchedOff) {
            std::string why = m.error.substr(0, m.error.find('\n'));
            p.items.push_back(info(why.size() > 80 ? why.substr(0, 77) + "..." : why));
        }
        if (!m.repo.empty()) {
            const size_t at = mi;
            p.items.push_back(action("Check for a newer version", [at] {
                if (at < g_lua.mods().size()) checkVersion(*g_lua.mods()[at]);
            }));
        }
        if (m.builtin() && GetFileAttributesW(m.dir.c_str()) == INVALID_FILE_ATTRIBUTES)
            p.items.push_back(info("Built into ViceMenu: it can be switched off, not removed"));
        else if (m.builtin())
            p.items.push_back(info("Built into ViceMenu: scripts\\time holds what it saved"));
        else
            p.items.push_back(action("Remove (to the Recycle Bin)", [folder] {
                if (!toRecycleBin(besideMe((L"scripts\\" + std::wstring(folder.begin(), folder.end())).c_str())))
                    return notifyf("%s: not removed (a file in use?)", folder.c_str());
                notifyf("%s removed (it is in the Recycle Bin)", folder.c_str());
                g_luaReload = g_keepModsPage = true;
            }));
        for (auto& it : p.items) it.id.clear();
        const int at = modListSlot(slot++);
        g_pages[at] = std::move(p);
        Item l;
        l.label = label + ": " + state;
        l.page = at;
        top.items.push_back(std::move(l));
    }
    top.items.push_back(info("Plugins (.asi)"));
    for (const AsiEntry& a : asiList()) {
        Page p{a.file, {}};
        const bool self = _stricmp(a.file.c_str(), "ViceMenu.asi") == 0;
        float most = 0, avg = a.index >= 0 && ptime && !a.error ? ptime(a.index, &most) : -1;
        char state[64];
        if (a.off) snprintf(state, sizeof(state), "%s", tr("off"));
        else if (a.error == VH_PLUGIN_SWITCHED_OFF) snprintf(state, sizeof(state), "%s", tr("switched off by ViceHook"));
        else if (a.error) snprintf(state, sizeof(state), "%s", tr("not loaded"));
        else if (avg >= 0) snprintf(state, sizeof(state), "%.2f ms", avg);
        else snprintf(state, sizeof(state), "%s", tr("on"));
        if (self) {
            p.items.push_back(info("ViceMenu itself: remove ViceMenu.asi to stop it"));
        } else if (reload) {
            bool& flag = g_modListFlags["asi:" + a.file];
            flag = !a.off;
            const std::string file = a.file;
            p.items.push_back(toggle("On", &flag, [file](bool v) {
                const std::wstring w = besideMe(std::wstring(file.begin(), file.end()).c_str()), off = w + L".off";
                if (!MoveFileExW(v ? off.c_str() : w.c_str(), v ? w.c_str() : off.c_str(), 0))
                    return notifyf("%s: not switched (a file in use?)", file.c_str());
                notifyf(v ? "%s on: plugins reload" : "%s off: plugins reload", file.c_str());
                modNote("", false, true);  // the reload, from the next frame
            }));
        }
        if (a.error == VH_PLUGIN_SWITCHED_OFF) p.items.push_back(info("ViceHook switched it off after its code faulted three times"));
        else if (a.error) p.items.push_back(info(trf("Not loaded: Windows error %u (ViceHook.log)", a.error)));
        else if (avg >= 0) p.items.push_back(info(trf("Time per frame: %.2f ms, at most %.2f ms", avg, most)));
        if (!self && reload) {
            const std::string file = a.file + (a.off ? ".off" : "");
            const bool loaded = !a.off && !a.error;
            p.items.push_back(action("Remove (to the Recycle Bin)", [file, loaded] {
                if (!toRecycleBin(besideMe(std::wstring(file.begin(), file.end()).c_str())))
                    return notifyf("%s: not removed (a file in use?)", file.c_str());
                notifyf("%s removed (it is in the Recycle Bin)", file.c_str());
                if (loaded) modNote("", false, true);
            }));
        }
        for (auto& it : p.items) it.id.clear();
        const int at = modListSlot(slot++);
        g_pages[at] = std::move(p);
        Item l;
        l.label = a.file + ": " + state;
        l.page = at;
        top.items.push_back(std::move(l));
    }
    // Data mods: the installer's records with game data. vicerpf rebuilt the game's files for them, so they change
    // only with the game closed.
    bool dataTitle = false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(besideMe(L"ViceHook-mods\\*.json").c_str(), &fd);
    for (BOOL more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileW(h, &fd)) {
        bool ok = false;
        const std::string rec = readFileText(besideMe((L"ViceHook-mods\\" + std::wstring(fd.cFileName)).c_str()), &ok);
        if (!ok || rec.find("\"data\":null") != std::string::npos || rec.find("\"data\": null") != std::string::npos ||
            rec.find("\"data\"") == std::string::npos)
            continue;
        if (!dataTitle) top.items.push_back(info("Data mods (they change with the game closed)")), dataTitle = true;
        const std::string id = vm::jsonField(rec, "id");
        top.items.push_back(info(trf("%s %s: install.bat -RemoveMod %s", vm::jsonField(rec, "name").c_str(),
                                     vm::jsonField(rec, "version").c_str(), id.c_str())));
    }
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    for (auto& it : top.items)
        if (it.page >= 0 && it.page != MODZIP_P) it.id.clear();

    Page& zips = g_pages[MODZIP_P];
    zips = {tr("Install from a zip"), {}};
    for (const std::wstring& z : zipsToInstall()) {
        const std::string name = narrow(z.substr(z.find_last_of(L"\\/") + 1));
        zips.items.push_back(named(action(trf("Install %s", name.c_str()), [z] {
            if (g_modJobs > 0) return notify("An install or a check is still running");
            g_modJobs++;
            notify("Installing...");
            if (HANDLE t = CreateThread(nullptr, 0, installThread, new std::wstring(z), 0, nullptr)) CloseHandle(t);
            else g_modJobs--;
        }), ""));
    }
    if (zips.items.empty()) zips.items.push_back(info("No .zip in Downloads or beside ViceMenu.asi"));
    zips.items.push_back(info("A Lua mod zip, or a package without game data"));
    zips.items.push_back(info("A package with game data: install.bat -Mod"));
}
