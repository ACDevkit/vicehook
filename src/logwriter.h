// ViceHook.log's writer (B21). vhLog used to write and flush each line on the thread that called it, script fibers and
// the game's own threads included, so a slow disk or a busy log stalled a frame. Now vhLog hands the line over here
// and returns: a thread of its own writes what waits and flushes, woken at once, so a line is in the file within a few
// milliseconds. A crash writes what still waits on the crashing thread (flushNow, from the crash report).
#pragma once

#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct LogWriter {
    // Starts the thread that writes to FILE. Once only; FILE stays open for the process.
    void start(FILE* file) {
        f = file;
        std::thread([this] { run(); }).detach();
    }
    bool on() const { return f != nullptr; }  // started: else the caller writes itself (tests, before start)
    void add(std::string line) {
        {
            std::lock_guard<std::mutex> l(m);
            pending.push_back(std::move(line));
        }
        cv.notify_one();
    }
    // What waits, written by the caller: for a crash. Skipped when the lock is held (the crash came inside add).
    void flushNow() {
        std::unique_lock<std::mutex> l(m, std::try_to_lock);
        if (!l.owns_lock()) return;
        std::vector<std::string> batch;
        batch.swap(pending);
        l.unlock();
        write(batch);
    }
    // Lines handed over and not written yet (for tests)
    size_t waiting() {
        std::lock_guard<std::mutex> l(m);
        return pending.size();
    }

private:
    void run() {
        std::unique_lock<std::mutex> l(m);
        for (;;) {
            cv.wait(l, [this] { return !pending.empty(); });
            std::vector<std::string> batch;
            batch.swap(pending);
            l.unlock();
            write(batch);
            l.lock();
        }
    }
    void write(const std::vector<std::string>& batch) {
        if (!f || batch.empty()) return;
        for (const std::string& s : batch) fwrite(s.data(), 1, s.size(), f), fputc('\n', f);
        fflush(f);
    }
    FILE* f = nullptr;
    std::mutex m;
    std::condition_variable cv;
    std::vector<std::string> pending;
};
