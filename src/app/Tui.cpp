// ============================================================================
//  AX25Net - an AX.25 / TCP-IP / IRC network stack for amateur radio, C++11.
//  SPDX-License-Identifier: MIT
// ----------------------------------------------------------------------------
//  File:   src/app/Tui.cpp
//  Layer:  Program (ax25net tui)
//
//  What this file does
//  -------------------
//  Tui.h.  The settings form is made from the schema (Config.h): one
//  section per INI section, one field per key (a text field, a number, a
//  check box or a choice), each with its help as the tooltip.  The form
//  edits a copy; Apply checks it, saves it and restarts the station.  Log
//  and IRC lines come from the network thread through an inbox.
// ============================================================================
#include "app/Tui.h"

#include <cstdio>
#include <thread>

#include "core/Log.h"
#include "core/Text.h"

namespace axn {
namespace app {

using namespace gfx::ui;

namespace {

std::string bytes(std::uint64_t n) {
    char b[32];
    if (n < 10000) std::snprintf(b, sizeof b, "%llu B", static_cast<unsigned long long>(n));
    else if (n < 10000000) std::snprintf(b, sizeof b, "%.1f kB", n / 1000.0);
    else std::snprintf(b, sizeof b, "%.1f MB", n / 1e6);
    return b;
}

std::string age(std::uint64_t ms) {
    const std::uint64_t s = ms / 1000;
    char b[32];
    if (s < 3600) std::snprintf(b, sizeof b, "%llu:%02llu", static_cast<unsigned long long>(s / 60), static_cast<unsigned long long>(s % 60));
    else std::snprintf(b, sizeof b, "%lluh%02llu", static_cast<unsigned long long>(s / 3600), static_cast<unsigned long long>((s / 60) % 60));
    return b;
}

}  // namespace

Tui::Tui(App& app, Loop& loop, Config& cfg, const std::string& path)
    : app_(app), loop_(loop), cfg_(cfg), edit_(cfg), path_(path), ircBox_("IRC: what happens"), logBox_("Log"), formBox_("Settings  (Apply and save restarts the station)"),
      rebuild_(false), inbox_(new Inbox) {
    title_.setAttrs(Bold);
    tabs_.tabs = {"1 Station", "2 Sessions", "3 IRC", "4 Settings", "5 Log"};

    transports_.title = "Transports";
    transports_.addColumn("Name", 12);
    transports_.addColumn("Type", 11);
    transports_.addColumn("Endpoint", 24);
    transports_.addColumn("State", 0);
    transports_.addColumn("Sessions", 9, gfx::Align::Right);
    transports_.addColumn("Frames in", 10, gfx::Align::Right);
    transports_.addColumn("Frames out", 11, gfx::Align::Right);
    peers_.title = "Peer links";
    peers_.addColumn("Peer", 10);
    peers_.addColumn("Call", 10);
    peers_.addColumn("State", 9);
    peers_.addColumn("Channels", 9, gfx::Align::Right);
    peers_.addColumn("Via", 0);
    services_.title = "Services";
    services_.addColumn("Name", 10);
    services_.addColumn("Address", 10);
    services_.addColumn("What", 0);

    sessions_.title = "Sessions (x closes the selected one)";
    sessions_.sortable = false;
    sessions_.addColumn("Via", 10);
    sessions_.addColumn("Kind", 5);
    sessions_.addColumn("Local", 10);
    sessions_.addColumn("Remote", 10);
    sessions_.addColumn("Dir", 4);
    sessions_.addColumn("State", 11);
    sessions_.addColumn("Service", 0);
    sessions_.addColumn("In", 9, gfx::Align::Right);
    sessions_.addColumn("Out", 9, gfx::Align::Right);
    sessions_.addColumn("Queued", 8, gfx::Align::Right);
    sessions_.addColumn("Age", 7, gfx::Align::Right);

    channels_.title = "Channels";
    channels_.addColumn("Channel", 14);
    channels_.addColumn("Users", 6, gfx::Align::Right);
    channels_.addColumn("Modes", 7);
    channels_.addColumn("Topic", 0);
    users_.title = "Users";
    users_.addColumn("Nick", 12);
    users_.addColumn("Mode", 7);
    users_.addColumn("Server", 18);
    users_.addColumn("Via", 0);
    users_.addColumn("Channels", 0);
    users_.addColumn("Idle", 6, gfx::Align::Right);
    links_.title = "IRC server links";
    links_.addColumn("Peer", 12);
    links_.addColumn("Server", 24);
    links_.addColumn("State", 10);
    links_.addColumn("Users", 0);

    form_.setFieldWidth(56);
    ircView_.setMarkup(false);
    ircView_.setBorder(Border::None);
    ircView_.setMaxLines(2000);
    logView_.setMarkup(false);
    logView_.setBorder(Border::None);
    logView_.setMaxLines(3000);

    // ---- commands
    Actions& acts = app_.actions();
    acts.add("station", "Station", [this]() { setPage(0); }).key('1');
    acts.add("sessions", "Sessions", [this]() { setPage(1); }).key('2');
    acts.add("irc", "IRC", [this]() { setPage(2); }).key('3');
    acts.add("settings", "Settings", [this]() { setPage(3); }).key('4');
    acts.add("log", "Log", [this]() { setPage(4); }).key('5');
    acts.add("close", "Close session", [this]() {
            std::lock_guard<std::recursive_mutex> g(loop_.mutex());
            const int i = sessions_.selected;
            if (i < 0 || i >= static_cast<int>(rows_.size()) || rows_[static_cast<std::size_t>(i)]->closed()) {
                app_.notify("select an open session (page 2)", 4, Tone::Bad);
                return;
            }
            rows_[static_cast<std::size_t>(i)]->close();
            app_.notify("closing the session with " + rows_[static_cast<std::size_t>(i)]->remote, 4, Tone::Good);
        }).key('x');
    acts.add("ui", "UI frame...", [this]() {
            app_.ask("Send a UI frame (PID F0) on every KISS transport", "DEST text:", "CQ ", [this](const std::string& t) {
                const std::vector<std::string> w = words(t);
                if (w.size() < 2) return;
                std::lock_guard<std::recursive_mutex> g(loop_.mutex());
                if (!station_) return;
                const std::string text = trim(t.substr(t.find(w[0]) + w[0].size()));
                std::string err;
                std::vector<std::uint8_t> info(text.begin(), text.end());
                const bool ok = station_->stack().sendUi("*", w[0], 0xF0, info, err);
                app_.notify(ok ? "sent to " + upper(w[0]) : err, 4, ok ? Tone::Good : Tone::Bad);
            });
        }).key('u');
    acts.add("restart", "Restart", [this]() {
            restart();
            app_.notify(startError_.empty() ? "station restarted" : "not started: " + startError_, 5, startError_.empty() ? Tone::Good : Tone::Bad);
        }).key('r');
    acts.add("quit", "Quit", [this]() { app_.quit(); }).key('q');
    toolbar_.action("station").action("sessions").action("irc").action("settings").action("log").action("close").action("ui").action("restart").action("quit");

    Layout stationPage = column().add(transports_, flex(2)).add(row().gap(1).add(peers_, flex()).add(services_, flex()), flex(2));
    Layout ircPage = column()
                         .add(row().gap(1).add(channels_, flex(2)).add(users_, flex(3)), flex(2))
                         .add(links_, fixed(5))
                         .add(framed(ircBox_, ircView_), flex(3));
    app_.setLayout(column()
                       .add(toolbar_, fit())
                       .add(row().padding(0, 1, 0, 1).add(title_, flex()), fixed(1))
                       .add(tabs_, fixed(1))
                       .add(stack()
                                .add(stationPage)
                                .add(sessions_)
                                .add(ircPage)
                                .add(framed(formBox_, form_))
                                .add(framed(logBox_, logView_))
                                .page([this]() { return tabs_.selected; }),
                            flex())
                       .add(status_, fixed(1)));
    app_.autoFocus = false;

    // ---- the log and the IRC view, from the network thread
    std::shared_ptr<Inbox> inbox = inbox_;
    sink_ = log::addSink([inbox](log::Level, const std::string& line) {
        std::lock_guard<std::mutex> g(inbox->mutex);
        inbox->log.push_back(line);
        if (inbox->log.size() > 5000) inbox->log.pop_front();
    });
    std::vector<std::string> old = log::recent(200);
    for (std::size_t i = 0; i < old.size(); ++i) logView_.appendLine(old[i]);

    buildForm();
    restart();
    if (!startError_.empty()) app_.notify("not started: " + startError_ + "  (4: Settings)", 10, Tone::Bad);
}

Tui::~Tui() {
    log::removeSink(sink_);
    shutdown();
    form_.clear();
}

void Tui::shutdown() {
    std::lock_guard<std::recursive_mutex> g(loop_.mutex());
    if (station_) station_->stop();
    station_.reset();
    rows_.clear();
}

void Tui::setPage(int p) {
    if (p >= 0 && p < static_cast<int>(tabs_.tabs.size())) tabs_.selected = p;
}

void Tui::restart() {
    std::lock_guard<std::recursive_mutex> g(loop_.mutex());
    rows_.clear();
    if (station_) station_->stop();
    station_.reset(new Station(loop_, cfg_));
    startError_.clear();
    if (!station_->start(startError_)) {
        station_.reset();
        return;
    }
    if (irc::Server* s = station_->irc()) {
        std::shared_ptr<Inbox> inbox = inbox_;
        s->onEvent = [inbox](const std::string& line) {
            std::lock_guard<std::mutex> g(inbox->mutex);
            inbox->irc.push_back(line);
            if (inbox->irc.size() > 5000) inbox->irc.pop_front();
        };
    }
}

// ---------------------------------------------------------------- settings form

void Tui::buildForm() {
    form_.clear();
    // (widgets of the old form live one more rebuild: the form may still be in its event)
    retired_.clear();
    retired_.swap(owned_);
    fields_.clear();
    help_.clear();
    std::size_t nd = 0;
    const SectionDef* defs = sectionDefs(nd);
    for (int pass = 0; pass < 2; ++pass)
        for (std::size_t d = 0; d < nd; ++d) {
            if (defs[d].repeated != (pass == 1)) continue;
            for (std::size_t si = 0; si < edit_.sections.size(); ++si) {
                const std::string sec = edit_.sections[si].name;
                if (sectionType(sec) != defs[d].type) continue;
                form_.section("[" + sec + "]  " + defs[d].help, true);
                for (std::size_t k = 0; k < defs[d].count; ++k) {
                    const KeyDef& kd = defs[d].keys[k];
                    const std::string value = edit_.get(sec, kd.name);
                    Field f;
                    f.section = sec;
                    f.key = kd.name;
                    f.kind = kd.kind;
                    f.text = 0;
                    f.spin = 0;
                    f.toggle = 0;
                    f.choice = 0;
                    Widget* w = 0;
                    if (kd.kind == Text) {
                        TextInput* t = new TextInput(kd.value);
                        t->setText(value);
                        f.text = t;
                        w = t;
                    } else if (kd.kind == Int) {
                        long v = 0;
                        toInt(value, v);
                        SpinBox* s = new SpinBox(std::string(), kd.min, kd.max, static_cast<double>(v), 1);
                        f.spin = s;
                        w = s;
                    } else if (kd.kind == Bool) {
                        Toggle* t = new Toggle(std::string(), truthy(value));
                        f.toggle = t;
                        w = t;
                    } else {
                        f.choices = choicesOf(kd);
                        int sel = 0;
                        for (std::size_t c = 0; c < f.choices.size(); ++c)
                            if (f.choices[c] == value) sel = static_cast<int>(c);
                        Dropdown* dd = new Dropdown(std::string(), f.choices, sel);
                        f.choice = dd;
                        w = dd;
                    }
                    w->tooltip = sec + "." + kd.name + ": " + kd.help;
                    help_[w] = w->tooltip;
                    owned_.push_back(std::unique_ptr<Widget>(w));
                    form_.add(kd.name, *w);
                    fields_.push_back(f);
                }
            }
        }
    form_.separator();
    form_.button("Apply and save", [this]() {
        std::string e;
        if (apply(e)) app_.notify("saved to " + path_ + "; station restarted" + (startError_.empty() ? std::string() : ", but: " + startError_), 6,
                                  startError_.empty() ? Tone::Good : Tone::Bad);
        else app_.notify(e, 8, Tone::Bad);
    });
    form_.button("Add section...", [this]() {
        app_.ask("Add a section", "transport.NAME, service.NAME, forward.NAME or peer.NAME:", "transport.", [this](const std::string& name) {
            std::string e;
            if (!addSection(trim(name), e)) app_.notify(e, 6, Tone::Bad);
            else app_.notify("[" + trim(name) + "] added: fill it in, then Apply", 5, Tone::Good);
        });
    });
    form_.button("Remove section...", [this]() {
        app_.ask("Remove a section", "Section (e.g. transport.radio):", "", [this](const std::string& name) {
            removeSection(trim(name));
            app_.notify("[" + trim(name) + "] removed (Apply to keep it so)", 5, Tone::Good);
        });
    });
    form_.button("Revert", [this]() {
        edit_ = cfg_;
        rebuild_ = true;
    });
    form_.note("Settings file: " + path_ + ".  Every key is in it; `ax25net keys` explains each.");
}

bool Tui::collect(Config& out, std::string& error) const {
    out = edit_;
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        const Field& f = fields_[i];
        std::string v;
        if (f.text) v = f.text->text;
        else if (f.spin) v = std::to_string(static_cast<long>(f.spin->value));
        else if (f.toggle) v = f.toggle->checked ? "yes" : "no";
        else if (f.choice) v = f.choice->selected >= 0 && f.choice->selected < static_cast<int>(f.choices.size()) ? f.choices[static_cast<std::size_t>(f.choice->selected)] : std::string();
        if (!out.set(f.section, f.key, v, error)) return false;
    }
    return true;
}

bool Tui::apply(std::string& error) {
    Config n;
    if (!collect(n, error)) return false;
    if (trim(n.get("station", "callsign")).empty()) {
        error = "station.callsign is empty";
        return false;
    }
    cfg_ = n;
    edit_ = n;
    if (!cfg_.write(path_, error)) return false;
    restart();
    return true;
}

bool Tui::addSection(const std::string& name, std::string& error) {
    Config n;
    if (!collect(n, error)) return false;
    if (!n.addSection(name, error)) return false;
    edit_ = n;
    rebuild_ = true;
    return true;
}

void Tui::removeSection(const std::string& name) {
    Config n;
    std::string e;
    if (!collect(n, e)) n = edit_;
    n.removeSection(name);
    edit_ = n;
    rebuild_ = true;
}

// ---------------------------------------------------------------- every frame

void Tui::drainInbox() {
    std::deque<std::string> logs, irc;
    {
        std::lock_guard<std::mutex> g(inbox_->mutex);
        logs.swap(inbox_->log);
        irc.swap(inbox_->irc);
    }
    for (std::size_t i = 0; i < logs.size(); ++i) logView_.appendLine(logs[i]);
    for (std::size_t i = 0; i < irc.size(); ++i) ircView_.appendLine(irc[i]);
}

void Tui::tick() {
    if (rebuild_) {
        rebuild_ = false;
        buildForm();
    }
    drainInbox();
    std::map<Widget*, std::string>::const_iterator h = help_.find(form_.focusedWidget());
    form_.tooltip = h == help_.end() ? std::string() : h->second;

    const gfx::Theme& th = app_.theme();
    status_.clear();
    std::lock_guard<std::recursive_mutex> g(loop_.mutex());
    const std::string call = upper(cfg_.get("station", "callsign"));
    if (!station_) {
        title_.setText("AX25Net  " + call + "   not running: " + startError_);
        status_.addLeft("STOPPED", th.accentText, th.bad);
        status_.addRight("4 settings  r restart  q quit");
        return;
    }
    Stack& st = station_->stack();
    std::string where;
    if (station_->host() && station_->host()->port() > 0) where += "   host API :" + std::to_string(station_->host()->port());
    if (station_->irc() && station_->irc()->port() > 0) where += "   IRC :" + std::to_string(station_->irc()->port());
    title_.setText("AX25Net  " + st.mycall().str() + where);

    // transports
    std::vector<Transport*> ts = st.transports();
    std::vector<std::vector<std::string> > rows;
    int up = 0;
    for (std::size_t i = 0; i < ts.size(); ++i) {
        if (ts[i]->up()) ++up;
        rows.push_back({ts[i]->name(), ts[i]->type(), ts[i]->endpoint(), ts[i]->status(), std::to_string(ts[i]->sessions()),
                        std::to_string(ts[i]->stats().framesIn), std::to_string(ts[i]->stats().framesOut)});
    }
    transports_.rows = rows;
    rows.clear();
    if (PeerLinks* pl = station_->peers()) {
        std::vector<Link*> ls = pl->links();
        for (std::size_t i = 0; i < ls.size(); ++i)
            rows.push_back({ls[i]->def().name, ls[i]->def().call, Link::stateName(ls[i]->state()), std::to_string(ls[i]->channels()),
                            ls[i]->carrier() ? ls[i]->carrier()->via : ls[i]->def().via});
    }
    peers_.rows = rows;
    rows.clear();
    std::vector<Stack::ServiceInfo> sv = st.services();
    if (station_->node()) rows.push_back({"node", st.mycall().str(), "the prompt (S, C <service>, I, B)"});
    for (std::size_t i = 0; i < sv.size(); ++i) rows.push_back({sv[i].name, sv[i].ssid >= 0 ? st.address(sv[i].ssid).str() : "-", sv[i].description});
    if (station_->peers()) rows.push_back({"link", st.address(station_->peers()->ssid()).str(), "peer links"});
    services_.rows = rows;

    // sessions
    rows_ = st.sessions();
    rows.clear();
    int open = 0;
    const Ms now = nowMs();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const Stream& s = *rows_[i];
        if (!s.closed()) ++open;
        rows.push_back({s.via, s.kind, s.local, s.remote, s.incoming ? "in" : "out", Stream::stateName(s.state()), s.service, bytes(s.bytesIn), bytes(s.bytesOut),
                        s.closed() ? std::string("-") : bytes(s.backlog()), age(now - s.opened)});
    }
    sessions_.rows = rows;

    // IRC
    int ircUsers = 0;
    rows.clear();
    std::vector<std::vector<std::string> > urows, lrows;
    if (irc::Server* srv = station_->irc()) {
        std::vector<irc::Server::ChannelView> cs = srv->channels();
        for (std::size_t i = 0; i < cs.size(); ++i) rows.push_back({cs[i].name, std::to_string(cs[i].members.size()), cs[i].modes, cs[i].topic});
        std::vector<irc::Server::UserView> us = srv->users();
        ircUsers = static_cast<int>(us.size());
        for (std::size_t i = 0; i < us.size(); ++i) urows.push_back({us[i].nick, us[i].mode, us[i].server, us[i].via, us[i].channels, std::to_string(us[i].idle)});
        std::vector<irc::Server::LinkView> ls = srv->links();
        for (std::size_t i = 0; i < ls.size(); ++i) lrows.push_back({ls[i].peer, ls[i].server, ls[i].state, std::to_string(ls[i].users)});
    }
    channels_.rows = rows;
    users_.rows = urows;
    links_.rows = lrows;

    status_.addLeft(up == static_cast<int>(ts.size()) && up > 0 ? "ON AIR" : up ? "PARTLY" : "NO TNC", th.accentText, up == static_cast<int>(ts.size()) && up > 0 ? th.good : th.warn);
    status_.addLeft(std::to_string(up) + "/" + std::to_string(ts.size()) + " transports up  " + std::to_string(open) + " sessions  " + std::to_string(ircUsers) + " IRC users" +
                    (station_->warnings().empty() ? std::string() : "  " + std::to_string(station_->warnings().size()) + " warnings (5 log)"));
    status_.addRight("1-5 pages  x close  u UI  r restart  q quit");
}

// ---------------------------------------------------------------- the program

int runTui(Config& cfg, const std::string& path, bool trueColor) {
    log::setStderr(false);
    App app(gfx::theme("amber"));
    app.setColorMode(trueColor ? gfx::ColorMode::TrueColor : gfx::ColorMode::Palette256);
    Loop loop;
    int rc = 0;
    {
        Tui tui(app, loop, cfg, path);
        std::thread net([&loop]() { loop.run(); });
        app.run(20, [&tui]() { tui.tick(); });
        loop.stop();
        net.join();
        tui.shutdown();
    }
    log::setStderr(true);
    return rc;
}

}  // namespace app
}  // namespace axn
