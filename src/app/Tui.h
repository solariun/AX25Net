// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Tui.h
//  Layer:  Program (ax25net tui)
//
//  What this file does
//  -------------------
//  The station in a terminal interface made of Graphicx widgets only (the
//  program draws nothing itself: make check-no-render).  Pages (tabs, or
//  keys 1-5):
//    1 Station   transports and their state, peer links, services
//    2 Sessions  every AX.25 / VARA / peer-link session (x closes one)
//    3 IRC       channels, users, server links and a live view
//    4 Settings  every INI key as a form; Apply saves and restarts the
//                station; sections can be added and removed
//    5 Log
//  The network runs on its own thread (the Loop); the interface locks the
//  loop's mutex while it reads or changes the station.  Tui is a class so
//  tests can drive it offscreen (Graphicx TestScreen); runTui() is the
//  program's.
// ============================================================================
#ifndef AXN_APP_TUI_H
#define AXN_APP_TUI_H

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <graphicx/tui.h>

#include "app/Config.h"
#include "app/Station.h"

namespace axn {
namespace app {

int runTui(Config& cfg, const std::string& path, bool trueColor = true);

class Tui {
public:
    Tui(gfx::ui::App& app, Loop& loop, Config& cfg, const std::string& path);
    ~Tui();
    void tick();                 // the station's state into the widgets (every frame)
    void restart();              // (re)builds the station from the settings
    void shutdown();
    void setPage(int page);
    int page() const { return tabs_.selected; }
    Station* station() { return station_.get(); }
    gfx::ui::Form& form() { return form_; }
    int formKeys() const { return static_cast<int>(fields_.size()); }  // settings fields shown
    // The form's values into a Config (false + error if one is invalid).
    bool collect(Config& out, std::string& error) const;
    bool apply(std::string& error);  // collect, save, restart
    bool addSection(const std::string& name, std::string& error);
    void removeSection(const std::string& name);
    std::string startError() const { return startError_; }

private:
    struct Field {
        std::string section, key;
        Kind kind;
        gfx::ui::TextInput* text;
        gfx::ui::SpinBox* spin;
        gfx::ui::Toggle* toggle;
        gfx::ui::Dropdown* choice;
        std::vector<std::string> choices;
    };
    void buildForm();
    void drainInbox();

    gfx::ui::App& app_;
    Loop& loop_;
    Config& cfg_;
    Config edit_;  // what the form shows
    std::string path_, startError_;
    std::unique_ptr<Station> station_;

    gfx::ui::Toolbar toolbar_;
    gfx::ui::Label title_;
    gfx::ui::Tabs tabs_;
    gfx::ui::Table transports_, peers_, services_, sessions_, channels_, users_, links_;
    gfx::ui::TextView ircView_, logView_;
    gfx::ui::Panel ircBox_, logBox_, formBox_;
    gfx::ui::Form form_;
    gfx::ui::StatusBar status_;
    std::vector<Field> fields_;
    std::vector<std::unique_ptr<gfx::ui::Widget> > owned_, retired_;
    std::map<gfx::ui::Widget*, std::string> help_;
    bool rebuild_;
    std::vector<StreamPtr> rows_;  // the sessions table's rows

    struct Inbox {
        std::mutex mutex;
        std::deque<std::string> log, irc;
    };
    std::shared_ptr<Inbox> inbox_;
    int sink_;
};

}  // namespace app
}  // namespace axn

#endif
