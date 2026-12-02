// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Log.h
//  Layer:  Core (log)
//
//  What this file does
//  -------------------
//  The log every part writes to: a level, a source ("kiss0", "irc", ...)
//  and a line.  Lines go to stderr (the daemon), to sinks (the TUI's log
//  panel, a log file) and to a ring of the newest 2000 lines.  Safe from
//  any thread; sinks are called under the log's lock and must not log.
// ============================================================================
#ifndef AXN_CORE_LOG_H
#define AXN_CORE_LOG_H

#include <functional>
#include <string>
#include <vector>

namespace axn {
namespace log {

enum Level { Debug = 0, Info = 1, Warn = 2, Error = 3 };

typedef std::function<void(Level level, const std::string& line)> Sink;

void write(Level level, const std::string& source, const std::string& text);
inline void debug(const std::string& s, const std::string& t) { write(Debug, s, t); }
inline void info(const std::string& s, const std::string& t) { write(Info, s, t); }
inline void warn(const std::string& s, const std::string& t) { write(Warn, s, t); }
inline void error(const std::string& s, const std::string& t) { write(Error, s, t); }

int addSink(Sink sink);          // returns an id
void removeSink(int id);
void setStderr(bool on);         // default on
void setLevel(Level minimum);    // default Info
Level parseLevel(const std::string& name);  // debug|info|warn|error
bool openFile(const std::string& path, std::string& error);  // also append to a file ("" closes)
std::vector<std::string> recent(std::size_t n);

}  // namespace log
}  // namespace axn

#endif
