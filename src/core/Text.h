// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/core/Text.h
//  Layer:  Core (text helpers)
//
//  What this file does
//  -------------------
//  Small string helpers used everywhere: trim, split, case, numbers,
//  "host:port" parsing, and line splitting for byte streams that end lines
//  with CR, LF or CR LF (packet terminals send CR alone).
// ============================================================================
#ifndef AXN_CORE_TEXT_H
#define AXN_CORE_TEXT_H

#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace axn {

inline std::string trim(const std::string& s) {
    const std::size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

inline std::string upper(std::string s) {
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
    return s;
}

inline std::string lower(std::string s) {
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    return s;
}

inline bool startsWith(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }

// Splits on `sep`; empty pieces kept unless skipEmpty.
inline std::vector<std::string> split(const std::string& s, char sep, bool skipEmpty = true) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == sep) {
            std::string t = trim(cur);
            if (!t.empty() || !skipEmpty) out.push_back(t);
            cur.clear();
        } else {
            cur += s[i];
        }
    }
    return out;
}

// Splits on runs of spaces (command lines).
inline std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == ' ' || s[i] == '\t') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur += s[i];
        }
    }
    return out;
}

inline std::string join(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) out += (i ? sep : std::string()) + v[i];
    return out;
}

// Whole decimal integer (optionally signed); false if anything else.
inline bool toInt(const std::string& s, long& out) {
    const std::string t = trim(s);
    if (t.empty()) return false;
    char* end = 0;
    out = std::strtol(t.c_str(), &end, 10);
    return end && *end == '\0';
}

inline bool truthy(const std::string& v) {
    const std::string l = lower(trim(v));
    return l == "yes" || l == "true" || l == "1" || l == "on";
}

// "host:port", ":port" or "port" (host defaults to `defHost`); false if the
// port is not 0-65535.
inline bool hostPort(const std::string& s, std::string& host, int& port, const std::string& defHost = "127.0.0.1") {
    const std::string t = trim(s);
    const std::size_t c = t.rfind(':');
    host = c == std::string::npos ? defHost : t.substr(0, c);
    if (host.empty()) host = defHost;
    long p = 0;
    if (!toInt(c == std::string::npos ? t : t.substr(c + 1), p) || p < 0 || p > 65535) return false;
    port = static_cast<int>(p);
    return true;
}

// Collects bytes and hands out whole lines, whatever ends them: CR, LF or
// CR LF (a CR LF counts once).  Lines longer than `max` are cut.
class LineSplitter {
public:
    explicit LineSplitter(std::size_t max = 4096) : max_(max), lastCr_(false) {}
    template <class F>
    void feed(const char* p, std::size_t n, F onLine) {
        for (std::size_t i = 0; i < n; ++i) {
            const char c = p[i];
            if (c == '\n' && lastCr_) {
                lastCr_ = false;
                continue;
            }
            lastCr_ = c == '\r';
            if (c == '\r' || c == '\n') {
                std::string l;
                l.swap(buf_);
                onLine(l);
            } else if (buf_.size() < max_) {
                buf_ += c;
            }
        }
    }
    void clear() {
        buf_.clear();
        lastCr_ = false;
    }
    const std::string& partial() const { return buf_; }

private:
    std::size_t max_;
    bool lastCr_;
    std::string buf_;
};

}  // namespace axn

#endif
