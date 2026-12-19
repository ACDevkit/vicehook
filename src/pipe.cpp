// The control pipe (docs/CONSOLE.md "Control pipe"): off unless ViceHook.ini has [pipe] on = 1. Then
// \\.\pipe\ViceHook takes console lines, one per line, from programs of the same Windows user on this PC (an editor, a
// macro pad, a script), runs each in the console's script as if typed into ViceHook's console, so natives work, the
// console open or not ("pad" and "key" at once,
// on the pipe's thread, as they only set input), and answers each with one
// line of JSON: {"ok":true,"lines":["..."]}. ok is false when a line it printed was an error.
#include <windows.h>

#include <sddl.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"

namespace {
struct Request {
    std::string line, reply;
    bool done = false;
};
std::mutex g_lock;
std::condition_variable g_doneCv;
std::deque<Request*> g_queue;
std::wstring g_name;
std::atomic<bool> g_stop{false};

std::string json(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
        else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else o += static_cast<char>(c);
    }
    return o + "\"";
}

// One client after another; each line it sends waits for the tick to run it.
DWORD WINAPI serve(void*) {
    // Only this Windows user: the pipe's owner (OW), no one else, and never from another PC.
    PSECURITY_DESCRIPTOR sd = nullptr;
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)", SDDL_REVISION_1, &sd, nullptr);
    SECURITY_ATTRIBUTES sa{sizeof(sa), sd, FALSE};
    while (!g_stop) {
        HANDLE pipe = CreateNamedPipeW(g_name.c_str(), PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1,
                                       64 * 1024, 64 * 1024, 0, sd ? &sa : nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            vhLog("pipe: %ls could not be made (%lu)", g_name.c_str(), GetLastError());
            break;
        }
        if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
            std::string buf;
            char chunk[4096];
            DWORD n;
            while (!g_stop && ReadFile(pipe, chunk, sizeof(chunk), &n, nullptr) && n) {
                buf.append(chunk, n);
                for (size_t nl; (nl = buf.find('\n')) != std::string::npos;) {
                    Request r;
                    r.line = buf.substr(0, nl);
                    if (!r.line.empty() && r.line.back() == '\r') r.line.pop_back();
                    buf.erase(0, nl + 1);
                    std::string text;
                    bool ok = false;
                    if (r.line.size() > 4096) r.reply = "{\"ok\":false,\"lines\":[\"a line is at most 4096 bytes\"]}";
                    else if (consolePress(r.line, &text, &ok)) {  // input state only: answered here, scripts held or not
                        vhLog("pipe: %s: %s", r.line.c_str(), text.c_str());
                        r.reply = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"lines\":[" + json(text) + "]}";
                    } else {
                        std::unique_lock<std::mutex> lock(g_lock);
                        g_queue.push_back(&r);
                        // The pause menu holds the scripts: a line no script took within 10 s is taken back unrun, so
                        // one native sent then doesn't block the pipe for the "pad" press that would close the menu
                        if (!g_doneCv.wait_for(lock, std::chrono::seconds(10), [&] { return r.done || g_stop.load(); })) {
                            auto it = std::find(g_queue.begin(), g_queue.end(), &r);
                            if (it != g_queue.end()) {
                                g_queue.erase(it);
                                r.reply = "{\"ok\":false,\"lines\":[\"not run: no script ran it within 10 s (the pause menu holds them)\"]}";
                                vhLog("pipe: %s: not run, no script tick within 10 s", r.line.c_str());
                            } else g_doneCv.wait(lock, [&] { return r.done || g_stop.load(); });  // running now: it ends
                        }
                    }
                    r.reply += "\n";
                    DWORD w;
                    WriteFile(pipe, r.reply.data(), static_cast<DWORD>(r.reply.size()), &w, nullptr);
                }
                if (buf.size() > 8192) buf.clear();
            }
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
    if (sd) LocalFree(sd);
    return 0;
}
}  // namespace

void pipeStart(const std::wstring& name) {
    g_name = name;
    g_stop = false;
    if (HANDLE t = CreateThread(nullptr, 0, serve, nullptr, 0, nullptr)) CloseHandle(t);
    vhLog("pipe: listening on %ls ([pipe] on = 1 in ViceHook.ini)", name.c_str());
}

// Each waiting line runs as a console line; its printed lines go back. Called from the console's script (console.cpp,
// consoleMain), a script fiber: the frame tick ran them before 0.15.0, where every native was refused.
void pipeRun() {
    std::deque<Request*> q;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        q.swap(g_queue);
    }
    for (Request* r : q) {
        bool ok = true;
        const std::vector<std::pair<std::string, bool>> out = consoleRunCaptured(r->line);
        std::string lines;
        for (auto& l : out) {
            if (!lines.empty()) lines += ",";
            lines += json(l.first);
            ok = ok && !l.second;
        }
        std::lock_guard<std::mutex> lock(g_lock);
        r->reply = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"lines\":[" + lines + "]}";
        r->done = true;
    }
    if (!q.empty()) g_doneCv.notify_all();
}
