// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Log.cpp
//  Layer:  Core (log)
//
//  What this file does
//  -------------------
//  Log.h: one mutex, a ring of lines, sinks, stderr and an optional file.
// ============================================================================
#include "Log.h"

#include <sys/time.h>

#include <cstdio>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>

namespace axn {
namespace log {

namespace {

struct State {
    std::mutex mutex;
    std::deque<std::string> ring;
    std::map<int, Sink> sinks;
    int nextId = 1;
    bool toStderr = true;
    Level level = Info;
    std::FILE* file = 0;
};

State& st() {
    static State s;
    return s;
}

const char* name(Level l) {
    switch (l) {
        case Debug: return "DBG";
        case Info: return "INF";
        case Warn: return "WRN";
        default: return "ERR";
    }
}

}  // namespace

void write(Level level, const std::string& source, const std::string& text) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (level < s.level) return;
    struct timeval tv;
    gettimeofday(&tv, 0);
    std::time_t t = tv.tv_sec;
    struct tm tmv;
    localtime_r(&t, &tmv);
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%02d:%02d:%02d.%03d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, static_cast<int>(tv.tv_usec / 1000));
    const std::string line = std::string(stamp) + " " + name(level) + " " + source + ": " + text;
    s.ring.push_back(line);
    while (s.ring.size() > 2000) s.ring.pop_front();
    if (s.toStderr) std::fprintf(stderr, "%s\n", line.c_str());
    if (s.file) {
        std::fprintf(s.file, "%s\n", line.c_str());
        std::fflush(s.file);
    }
    for (std::map<int, Sink>::iterator i = s.sinks.begin(); i != s.sinks.end(); ++i) i->second(level, line);
}

int addSink(Sink sink) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.sinks[s.nextId] = sink;
    return s.nextId++;
}

void removeSink(int id) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.sinks.erase(id);
}

void setStderr(bool on) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.toStderr = on;
}

void setLevel(Level minimum) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.level = minimum;
}

Level parseLevel(const std::string& n) {
    if (n == "debug") return Debug;
    if (n == "warn") return Warn;
    if (n == "error") return Error;
    return Info;
}

bool openFile(const std::string& path, std::string& error) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.file) std::fclose(s.file);
    s.file = 0;
    if (path.empty()) return true;
    s.file = std::fopen(path.c_str(), "a");
    if (!s.file) {
        error = "cannot open log file " + path;
        return false;
    }
    return true;
}

std::vector<std::string> recent(std::size_t n) {
    State& s = st();
    std::lock_guard<std::mutex> lock(s.mutex);
    std::vector<std::string> out;
    const std::size_t from = s.ring.size() > n ? s.ring.size() - n : 0;
    for (std::size_t i = from; i < s.ring.size(); ++i) out.push_back(s.ring[i]);
    return out;
}

}  // namespace log
}  // namespace axn
