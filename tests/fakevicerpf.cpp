// A stand-in vicerpf.exe for rpfmodtest: prints each argument it got on a line of its own ("arg: ..."), as UTF-8, then
// for `mod list` one JSON line. `catalog export GAME -o DIR` also writes the eight catalogue files into DIR, two
// weapons and one entry of each other kind, as vicerpf 0.7.0 does (catalogtest). `catalog glb GAME KIND KEY -o FILE` writes a red
// box as a .glb for any key but ffffffff, which fails with vicerpf's own error line (catalogtest's thumbGet checks). FAKE_VICERPF_SLEEP (ms) makes it wait first; FAKE_VICERPF_EXIT is its exit code. `--version` prints "vicerpf X.Y.Z" (the version in version.txt beside it, else 0.7.0), and FAKE_VICERPF_SHOWEXE makes a run print "exe: <its path>".
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fcntl.h>
#include <io.h>
#include <string>
#include <vector>

// a red box of 2 x 1 x 0.5 as a .glb, as tests/thumbtest.cpp makes it
static std::vector<unsigned char> boxGlb() {
    const float p[8][3] = {{-1, -.5f, -.25f}, {1, -.5f, -.25f}, {1, .5f, -.25f}, {-1, .5f, -.25f}, {-1, -.5f, .25f}, {1, -.5f, .25f}, {1, .5f, .25f}, {-1, .5f, .25f}};
    const unsigned short idx[36] = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6, 0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7, 0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
    std::vector<unsigned char> bin(sizeof(p) + sizeof(idx));
    memcpy(bin.data(), p, sizeof(p)), memcpy(bin.data() + sizeof(p), idx, sizeof(idx));
    char json[2048];
    snprintf(json, sizeof(json),
             "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
             "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1]}}],"
             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":36,\"type\":\"SCALAR\"}],"
             "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],\"buffers\":[{\"byteLength\":%zu}]}",
             sizeof(p), sizeof(p), sizeof(idx), bin.size());
    std::string js = json;
    while (js.size() % 4) js += ' ';
    std::vector<unsigned char> o;
    auto u32 = [&](unsigned v) { for (int i = 0; i < 4; i++) o.push_back(static_cast<unsigned char>(v >> (8 * i))); };
    u32(0x46546C67), u32(2), u32(static_cast<unsigned>(12 + 8 + js.size() + 8 + bin.size()));
    u32(static_cast<unsigned>(js.size())), u32(0x4E4F534A), o.insert(o.end(), js.begin(), js.end());
    u32(static_cast<unsigned>(bin.size())), u32(0x004E4942), o.insert(o.end(), bin.begin(), bin.end());
    return o;
}

static void out(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    fwrite(s.data(), 1, s.size(), stdout);
}

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_BINARY);  // "\n" as vicerpf prints it, not "\r\n"
    wchar_t buf[64] = {};
    if (GetEnvironmentVariableW(L"FAKE_VICERPF_SLEEP", buf, 64)) Sleep(static_cast<DWORD>(_wtoi(buf)));
    if (argc == 2 && std::wstring(argv[1]) == L"--version") {  // "vicerpf X.Y.Z": X.Y.Z from version.txt beside this file, else 0.7.0
        std::wstring dir = argv[0];
        dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
        char v[64] = "0.7.0";
        if (FILE* f = nullptr; !_wfopen_s(&f, (dir + L"version.txt").c_str(), L"rb") && f) {
            size_t n = fread(v, 1, sizeof(v) - 1, f);
            v[n] = 0;
            fclose(f);
        }
        printf("vicerpf %s\n", v);
        return 0;
    }
    const bool showExe = GetEnvironmentVariableW(L"FAKE_VICERPF_SHOWEXE", buf, 64) != 0;
    if (showExe) out(std::wstring(L"exe: ") + argv[0] + L"\n");
    for (int i = 1; i < argc; ++i) out(L"arg: " + std::wstring(argv[i]) + L"\n");
    if (argc > 2 && std::wstring(argv[1]) == L"mod" && std::wstring(argv[2]) == L"list")
        out(L"{\"name\":\"fake-mod\",\"version\":\"1.0.0\"}\n");
    if (argc > 7 && std::wstring(argv[1]) == L"catalog" && std::wstring(argv[2]) == L"glb" && std::wstring(argv[6]) == L"-o") {
        if (std::wstring(argv[5]) == L"ffffffff") {
            out(L"error: no weapon with key ffffffff\n");
            fflush(stdout);
            return 1;
        }
        FILE* f = nullptr;
        if (_wfopen_s(&f, argv[7], L"wb") || !f) return 3;
        const std::vector<unsigned char> g = boxGlb();
        fwrite(g.data(), 1, g.size(), f);
        fclose(f);
    }
    if (argc > 5 && std::wstring(argv[1]) == L"catalog" && std::wstring(argv[2]) == L"export" && std::wstring(argv[4]) == L"-o") {
        const wchar_t* kinds[] = {L"weapon", L"vehicle", L"ped", L"clothing", L"kit", L"part", L"paint", L"shopitem"};
        for (const wchar_t* k : kinds) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, (std::wstring(argv[5]) + L"\\" + k + L".json").c_str(), L"wb") || !f) return 3;
            if (!wcscmp(k, L"weapon"))
                fputs("[\n  {\n    \"id\": \"\",\n    \"key\": \"01b42dd9\",\n    \"kind\": \"weapon\",\n    \"label\": \"01b42dd9\",\n"
                      "    \"name\": \"Kozlov Hind\"\n  },\n  {\"id\": \"\", \"key\": \"117c38e9\", \"kind\": \"weapon\", \"label\": \"117c38e9\", "
                      "\"name\": \"\"}\n]\n", f);
            else if (!wcscmp(k, L"part"))
                fputs("[{\"id\": \"\", \"key\": \"00022ae1\", \"kind\": \"part\", \"label\": \"17b2eb72\", \"models\": [\"deviant\"], \"name\": \"\", \"slot\": \"45080836\"},"
                      " {\"id\": \"\", \"key\": \"3459b82d\", \"kind\": \"part\", \"label\": \"ed96fa1b\", \"models\": [], \"name\": \"\", \"slot\": \"39d5e253\","
                      " \"values\": {\"3d37e0df\": 0.7, \"af61c6da\": 0, \"width\": 0.3}}]", f);
            else if (!wcscmp(k, L"vehicle"))
                fputs("[{\"id\": \"deviant\", \"key\": \"a6476a758597b199\", \"kind\": \"vehicle\", \"label\": \"4135760f\", \"name\": \"'72 Deviant \\\"x\\\"\"}]", f);
            else
                fputs("[]", f);
            fclose(f);
        }
    }
    fflush(stdout);
    fprintf(stderr, "on stderr\n");
    if (GetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", buf, 64)) return _wtoi(buf);
    return 0;
}
