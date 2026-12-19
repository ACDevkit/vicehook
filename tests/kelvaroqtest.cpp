// kelvaroqtest: ViceHookKelvaroq.dll (loader/kelvaroq.cpp) called the way Kelvaroq's docs say: once, with the title's
// structure. In a folder of its own (a copy of the adapter, and of ViceHook.dll for the cases that need it):
// a wrong version is refused, no ViceHook.dll beside it is refused, an image under 64 MB is refused by ViceHook, and a
// 64 MB image is taken: kelvaroq_on_title_mapped returns 0 and ViceHook.log says it was given.
// Usage: kelvaroqtest <ViceHookKelvaroq.dll> <ViceHook.dll>
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

struct TitleInfo {
    uint32_t structSize, version;
    void* imageBase;
    uint64_t imageSize;
    const wchar_t* exePath;
};
using Entry = int32_t (*)(const TitleInfo*);

int g_fail;
void check(const char* what, bool ok, long got) {
    printf("%s %s (got %ld)\n", ok ? "pass" : "FAIL", what, got);
    g_fail += !ok;
}

std::wstring freshDir(const wchar_t* name) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring d = std::wstring(tmp) + name + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

Entry loadFrom(const std::wstring& dir, const wchar_t* adapter, const wchar_t* hook) {
    const std::wstring a = dir + L"\\ViceHookKelvaroq.dll";
    if (!CopyFileW(adapter, a.c_str(), FALSE)) return nullptr;
    if (hook && !CopyFileW(hook, (dir + L"\\ViceHook.dll").c_str(), FALSE)) return nullptr;
    HMODULE m = LoadLibraryW(a.c_str());
    return m ? reinterpret_cast<Entry>(GetProcAddress(m, "kelvaroq_on_title_mapped")) : nullptr;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return printf("usage: kelvaroqtest <ViceHookKelvaroq.dll> <ViceHook.dll>\n"), 2;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);

    // No ViceHook.dll beside it (its own folder, so a second copy of the adapter loads)
    Entry alone = loadFrom(freshDir(L"vhkelvaroq-alone-"), argv[1], nullptr);
    if (!alone) return printf("FAIL the adapter would not load or has no kelvaroq_on_title_mapped\n"), 1;
    TitleInfo good{sizeof(TitleInfo), 1, nullptr, 0, exe};
    check("no ViceHook.dll beside the adapter: refused (2)", alone(&good) == 2, alone(&good));

    const std::wstring dir = freshDir(L"vhkelvaroq-");
    Entry entry = loadFrom(dir, argv[1], argv[2]);
    if (!entry) return printf("FAIL the adapter would not load beside ViceHook.dll\n"), 1;
    TitleInfo wrong = good;
    wrong.version = 2;
    check("a structure of another version: refused (1)", entry(&wrong) == 1, entry(&wrong));
    wrong = good, wrong.structSize = 16;
    check("a structure under 32 bytes: refused (1)", entry(&wrong) == 1, entry(&wrong));
    check("a null structure: refused (1)", entry(nullptr) == 1, 0);

    // This program's own image is under 64 MB: ViceHook refuses it
    auto self = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(self + reinterpret_cast<IMAGE_DOS_HEADER*>(self)->e_lfanew);
    TitleInfo small = good;
    small.imageBase = self, small.imageSize = nt->OptionalHeader.SizeOfImage;
    check("an image under 64 MB: ViceHook refuses it (5)", entry(&small) == 5, entry(&small));

    // A 64 MB image: this program's headers, SizeOfImage set to the region's size
    const uint64_t size = 64ull << 20;
    auto big = static_cast<uint8_t*>(VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!big) return printf("FAIL no 64 MB for the image\n"), 1;
    memcpy(big, self, nt->OptionalHeader.SizeOfHeaders);
    auto bigNt = reinterpret_cast<IMAGE_NT_HEADERS*>(big + reinterpret_cast<IMAGE_DOS_HEADER*>(big)->e_lfanew);
    bigNt->OptionalHeader.SizeOfImage = static_cast<DWORD>(size);
    TitleInfo title = good;
    title.imageBase = big, title.imageSize = size;
    TitleInfo off = title;
    off.imageSize = size - 4096;
    check("an image whose size doesn't match its header: refused (5)", entry(&off) == 5, entry(&off));
    const int32_t r = entry(&title);
    check("a 64 MB image: taken (0)", r == 0, r);

    bool said = false;
    for (int i = 0; i < 50 && !said; i++) {
        Sleep(100);
        std::ifstream f(dir + L"\\ViceHook.log");
        std::stringstream ss;
        ss << f.rdbuf();
        said = ss.str().find("gameImageSet: the game image given") != std::string::npos;
    }
    check("ViceHook.log says the image was given", said, said);
    std::ifstream f(dir + L"\\ViceHookKelvaroq.log");
    std::stringstream ss;
    ss << f.rdbuf();
    check("ViceHookKelvaroq.log says it loaded ViceHook", ss.str().find("loaded ViceHook.dll") != std::string::npos, 0);
    printf(g_fail ? "FAIL\n" : "PASS\n");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_fail ? 1 : 0);  // ViceHook's start thread is still looking at the image
    return 0;
}
