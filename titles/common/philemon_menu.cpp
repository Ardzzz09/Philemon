// philemon_menu.cpp -- the in-game settings menu (Esc, or View + left stick click).
//
// Implements psxrecomp's PsxMenuProvider contract (psx_menu_host.h). The
// runtime keeps every policy (pause, live settings, saving); this file only
// presents rows and posts changes, so the engine itself stays unmodified.
//
// Threads: event() and is_open() run on the main thread; draw() may run on the
// render thread. Shared state is guarded by g_mu. Anything that touches files,
// SDL or the mod catalogue is queued by draw() and run by is_open(), which the
// runtime calls on the main thread once per frame.
#include "philemon_menu.h"

#include "psx_menu_host.h"
#include "psx_keybinds.h"
#include "internal_resolution.h"
#include "recomp_launcher.h"
#include "mod_plugins.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;

// ---------------------------------------------------------------- state
enum Act { UP, DOWN, LEFT, RIGHT, ACCEPT, BACK, PREV_TAB, NEXT_TAB, CLEAR };
enum Tab { T_CONTROLS, T_GAMEPAD, T_HOTKEYS, T_DISPLAY, T_AUDIO, T_EXTRAS, T_ADVANCED, T_STATES, T_GAME, T_COUNT };
const char *const kTabs[T_COUNT] = {"Keyboard", "Gamepad", "Shortcuts", "Display", "Audio", "Enhancements", "Advanced", "Save states", "Game"};

enum Capture { C_NONE, C_KEY, C_PAD, C_HOTKEY };

struct Choice { std::string value, label; };
struct Option { std::string id, label, desc, value; int type = 0; long long lo = 0, hi = 0, step = 1; bool disabled = false; std::vector<Choice> choices; };
struct Feature { std::string pkg, id, name, desc; bool on = false; std::vector<Option> opts; };
struct Slot { bool used = false; long long when = 0; };

std::recursive_mutex g_mu;
const PsxMenuHost *g_host = nullptr;
bool g_open = false;
std::vector<std::function<void()>> g_main;      // run on the main thread
std::vector<Act> g_acts;                        // navigation since the last draw
float g_mx = -1, g_my = -1, g_wheel = 0;
bool g_moved = false, g_click = false, g_rclick = false;

int g_tab = T_CONTROLS, g_focus = 0, g_cell = 0;
bool g_side = true;                             // focus is on the tab list
Capture g_cap = C_NONE;
int g_cap_row = 0, g_cap_cell = 0;
Uint64 g_cap_until = 0;
int g_confirm = -1;                             // row that asked "press again"
int g_confirm_tab = -1;
bool g_restart = false;                         // something waits for the next start
std::string g_note;
Uint64 g_note_until = 0;

fs::path g_dir;
std::vector<Feature> g_features;
std::vector<Option> g_prefs;                    // the engine's own player settings (settings.toml)
std::map<std::string, std::string> g_pref_page; // option id -> provider page
const RecompLauncherCModProvider *g_mods = nullptr;
std::vector<Slot> g_slots;
int g_volume = 100, g_deadzone = 10;
bool g_have_spanish = false, g_spanish = false;
bool g_second_game = false;                     // Persona 2 palette
bool g_cursor_was = true;
unsigned g_pad_held = 0;
std::map<int, Uint64> g_repeat;                 // held pad direction -> next repeat
std::vector<void (*)()> &listeners() { static std::vector<void (*)()> v; return v; }

void post(std::function<void()> f) { g_main.push_back(std::move(f)); }
void note(std::string s) { g_note = std::move(s); g_note_until = SDL_GetTicks() + 4500; }

// ---------------------------------------------------------------- ini files
// Changes single keys and leaves the rest of the player's file as it is.
std::string trim(std::string s) {
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
    return s.substr(i);
}
std::string lower(std::string s) { for (char &c : s) c = (char)std::tolower((unsigned char)c); return s; }
std::vector<std::string> read_lines(const fs::path &p) {
    std::vector<std::string> v; std::ifstream f(p); std::string l;
    while (std::getline(f, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); v.push_back(l); }
    return v;
}
bool write_lines(const fs::path &p, const std::vector<std::string> &v) {
    fs::path t = p; t += ".tmp";
    { std::ofstream f(t, std::ios::binary | std::ios::trunc); if (!f) return false; for (auto &l : v) f << l << '\n'; if (!f.flush()) return false; }
    std::error_code ec; fs::rename(t, p, ec);
    return !ec;
}
bool is_section(const std::string &line, std::string *name) {
    std::string t = trim(line);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']') return false;
    *name = lower(trim(t.substr(1, t.size() - 2))); return true;
}
// Sets key in [section]. With devices, also where a per-device copy
// "[section.<id>]" already has the key, which would otherwise win.
bool ini_set(const fs::path &p, const std::string &section, const std::string &key, const std::string &value, bool devices = false) {
    auto v = read_lines(p); const std::string S = lower(section), K = lower(key);
    std::string cur; bool done = false; size_t at = std::string::npos;
    for (size_t i = 0; i < v.size(); ++i) {
        if (is_section(v[i], &cur)) { if (cur == S) at = i + 1; continue; }
        const bool mine = cur == S, dev = devices && cur.rfind(S + ".", 0) == 0;
        if (mine && !trim(v[i]).empty()) at = i + 1;
        if (!mine && !dev) continue;
        const std::string t = trim(v[i]);
        const size_t eq = t.find('=');
        if (t.empty() || t[0] == ';' || t[0] == '#' || eq == std::string::npos || lower(trim(t.substr(0, eq))) != K) continue;
        v[i] = key + " = " + value; if (mine) done = true;
    }
    if (!done) {
        if (at == std::string::npos) { v.push_back("[" + section + "]"); at = v.size(); }
        v.insert(v.begin() + (long long)at, key + " = " + value);
    }
    return write_lines(p, v);
}
std::map<std::string, std::string> ini_get(const fs::path &p, const std::string &section) {
    std::map<std::string, std::string> m; std::string cur;
    for (auto &l : read_lines(p)) {
        if (is_section(l, &cur) || cur != lower(section)) continue;
        std::string t = l; const size_t c = t.find_first_of(";#"); if (c != std::string::npos) t.resize(c);
        const size_t eq = t.find('=');
        if (eq != std::string::npos) m[lower(trim(t.substr(0, eq)))] = trim(t.substr(eq + 1));
    }
    return m;
}

// ---------------------------------------------------------------- bindings
struct Btn { const char *key, *label; };
const Btn kBtns[PSX_KB_COUNT] = {
    {"up", "D-pad up"}, {"down", "D-pad down"}, {"left", "D-pad left"}, {"right", "D-pad right"},
    {"cross", "Cross"}, {"circle", "Circle"}, {"square", "Square"}, {"triangle", "Triangle"},
    {"l1", "L1"}, {"r1", "R1"}, {"l2", "L2"}, {"r2", "R2"}, {"l3", "L3"}, {"r3", "R3"},
    {"start", "Start"}, {"select", "Select"},
    {"ls_up", "Left stick up"}, {"ls_down", "Left stick down"}, {"ls_left", "Left stick left"}, {"ls_right", "Left stick right"},
    {"rs_up", "Right stick up"}, {"rs_down", "Right stick down"}, {"rs_left", "Right stick left"}, {"rs_right", "Right stick right"}};
const char *const kPadDefault[PSX_KB_COUNT] = {
    "dpup", "dpdown", "dpleft", "dpright", "a", "b", "x", "y", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger",
    "leftstick", "rightstick", "start", "back", "lefty-", "lefty+", "leftx-", "leftx+", "righty-", "righty+", "rightx-", "rightx+"};
std::string g_pad[PSX_KB_COUNT][2];

struct Hot { const char *key, *label, *def; };
const Hot kHot[] = {
    {"Fullscreen", "Toggle fullscreen", "Alt+Return"}, {"QuickSave", "Quick save", "F5"}, {"QuickLoad", "Quick load", "Shift+F5"},
    {"SaveStateMenu", "Save state picker", "F7"}, {"Rewind", "Rewind", "F8"}, {"Turbo", "Fast forward (hold)", "Tab"},
    {"TurboToggle", "Fast forward (toggle)", "F9"}, {"VolumeUp", "Volume up", "Keypad +"}, {"VolumeDown", "Volume down", "Keypad -"},
    {"Scanlines", "Toggle scanlines", "F6"}, {"DisplayPerf", "Show performance", "F"}, {"AnalogMode", "Analog button", "F3"},
    {"SwapControllerPorts", "Swap controller ports", "Ctrl+F6"}};
constexpr int kHotN = (int)(sizeof kHot / sizeof kHot[0]);
std::string g_hot[kHotN];

std::string pad_label(const std::string &s) {
    static const std::map<std::string, const char *> m = {
        {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"back", "View"}, {"start", "Menu"}, {"guide", "Guide"},
        {"leftstick", "Left stick click"}, {"rightstick", "Right stick click"}, {"leftshoulder", "LB"}, {"rightshoulder", "RB"},
        {"lefttrigger", "LT"}, {"lefttrigger+", "LT"}, {"righttrigger", "RT"}, {"righttrigger+", "RT"},
        {"dpup", "D-pad up"}, {"dpdown", "D-pad down"}, {"dpleft", "D-pad left"}, {"dpright", "D-pad right"},
        {"lefty-", "Left stick up"}, {"lefty+", "Left stick down"}, {"leftx-", "Left stick left"}, {"leftx+", "Left stick right"},
        {"righty-", "Right stick up"}, {"righty+", "Right stick down"}, {"rightx-", "Right stick left"}, {"rightx+", "Right stick right"}};
    auto i = m.find(lower(s));
    return s.empty() || lower(s) == "none" ? "-" : i == m.end() ? s : i->second;
}
std::string key_label(SDL_Scancode sc) {
    if (sc == SDL_SCANCODE_UNKNOWN) return "-";
    if (PSXKB_IS_MOUSE_SC(sc)) {
        static const char *const n[] = {"Left mouse", "Middle mouse", "Right mouse", "Mouse 4", "Mouse 5"};
        return n[(int)sc - PSXKB_MOUSE_SC_BASE - 1];
    }
    const char *n = SDL_GetScancodeName(sc);
    return n && *n ? n : "?";
}
void bindings_changed() {
    if (g_host && g_host->reload_bindings) g_host->reload_bindings();
    for (auto f : listeners()) f();
}
void load_bindings() {
    auto m = ini_get(g_dir / "input.ini", "mapping");
    for (int i = 0; i < PSX_KB_COUNT; ++i) {
        const auto it = m.find(kBtns[i].key);
        const std::string v = it == m.end() ? kPadDefault[i] : it->second;
        const size_t c = v.find(',');
        g_pad[i][0] = trim(v.substr(0, c)); g_pad[i][1] = c == std::string::npos ? "" : trim(v.substr(c + 1));
        for (auto &s : g_pad[i]) if (lower(s) == "none") s.clear();
    }
    auto h = ini_get(g_dir / "config.ini", "KeyMap");
    for (int i = 0; i < kHotN; ++i) {
        const auto it = h.find(lower(kHot[i].key));
        g_hot[i] = it == h.end() ? kHot[i].def : lower(it->second) == "none" ? "" : it->second;
    }
}
void save_pad(int i) {
    std::string v = g_pad[i][0];
    if (!g_pad[i][1].empty()) v += (v.empty() ? "" : ", ") + g_pad[i][1];
    if (v.empty()) v = "none";
    post([i, v] { if (!ini_set(g_dir / "input.ini", "mapping", kBtns[i].key, v, true)) note("Could not write input.ini"); bindings_changed(); });
}
void save_hot(int i) {
    const std::string v = g_hot[i].empty() ? "None" : g_hot[i];
    post([i, v] { if (!ini_set(g_dir / "config.ini", "KeyMap", kHot[i].key, v)) note("Could not write config.ini"); bindings_changed(); });
}
void set_key(int button, int cell, SDL_Scancode sc) {
    post([=] {
        if (cell) psx_keybinds_set_button_alt(1, button, sc); else psx_keybinds_set_button(1, button, sc);
        psx_keybinds_save(); bindings_changed();
    });
}

// ---------------------------------------------------------------- snapshots (main thread)
void refresh() {
    load_bindings();
    RecompLauncherCSettings ls{};
    if (g_host->launcher_settings_get) { g_host->launcher_settings_get(&ls); g_volume = ls.volume; g_deadzone = ls.deadzone[0]; }
    g_slots.clear();
    const int n = g_host->state_slot_count ? std::min(g_host->state_slot_count(), 10) : 0;
    for (int i = 0; i < n; ++i) { Slot s; s.used = g_host->state_info(i, &s.when) != 0; g_slots.push_back(s); }

    g_features.clear(); g_prefs.clear(); g_pref_page.clear(); g_have_spanish = false;
    static RecompLauncherCGameInfo gi; gi = RecompLauncherCGameInfo{};
    if (g_host->launcher_game_info) g_host->launcher_game_info(&gi);
    const RecompLauncherCModProvider *m = g_mods = gi.mods;
    if (m && m->feature_count && m->feature_get) {
        for (int i = 0; i < m->feature_count(m->ctx); ++i) {
            RecompLauncherCModFeature f{};
            if (!m->feature_get(m->ctx, i, &f)) continue;
            if (!std::strcmp(f.id, "spanish-text")) { g_have_spanish = true; continue; }
            // shown on their own rows, or for engine developers only
            static const char *const own[] = {"internal-resolution", "pgxp", "crt-filter", "image-filtering", "debug-server"};
            const bool prefs = !std::strcmp(f.package_id, "psx.runtime.settings");
            bool skip = f.has_error || (f.hidden && !f.enabled) || f.channel != 0;
            for (const char *o : own) skip = skip || (!prefs && !std::strcmp(f.id, o));
            if (skip) continue;
            Feature F; F.pkg = f.package_id; F.id = f.id; F.name = f.name; F.desc = f.description; F.on = f.enabled != 0;
            for (int j = 0; m->feature_option_get && j < f.option_count; ++j) {
                RecompLauncherCModOption o{};
                if (!m->feature_option_get(m->ctx, f.package_id, f.id, j, &o) || (!prefs && o.type > RECOMP_MOD_OPTION_INTEGER) || o.device_option) continue;
                Option O; O.id = o.id; O.label = o.label; O.desc = o.description; O.value = o.value; O.type = o.type;
                O.lo = o.min_value; O.hi = o.max_value; O.step = o.step ? o.step : 1; O.disabled = o.disabled != 0;
                for (int k = 0; m->feature_choice_get && k < o.choice_count; ++k) {
                    RecompLauncherCModChoice c{};
                    if (m->feature_choice_get(m->ctx, f.package_id, f.id, o.id, k, &c)) O.choices.push_back({c.value, c.label});
                }
                F.opts.push_back(std::move(O));
            }
            if (prefs) { for (auto &o : F.opts) { g_pref_page[o.id] = F.id; g_prefs.push_back(std::move(o)); } continue; }
            g_features.push_back(std::move(F));
        }
    }
    g_spanish = g_have_spanish;
    for (auto &l : read_lines(g_dir / "language.ini")) {
        const size_t eq = l.find('=');
        if (eq != std::string::npos && trim(l.substr(0, eq)) == "language") g_spanish = g_have_spanish && trim(l.substr(eq + 1)) != "en";
    }
}

void set_open(bool on) {
    if (on == g_open || !g_host) return;
    if (on) {
        refresh();
        g_side = true; g_focus = 0; g_cell = 0; g_cap = C_NONE; g_confirm = -1; g_note.clear(); g_acts.clear();
        g_mx = g_my = -1;
        g_cursor_was = SDL_CursorVisible(); SDL_ShowCursor();
    } else {
        g_cap = C_NONE; g_repeat.clear();
        if (!g_cursor_was) SDL_HideCursor();
    }
    g_open = on;
    if (g_host->set_paused) g_host->set_paused(on ? 1 : 0);
}

// ---------------------------------------------------------------- input (main thread)
void finish_capture() { g_cap = C_NONE; }
void got_key(SDL_Scancode sc) { set_key(g_cap_row, g_cap_cell, sc); finish_capture(); }
void got_pad(const std::string &s) {
    g_pad[g_cap_row][g_cap_cell] = s;
    if (g_pad[g_cap_row][0] == g_pad[g_cap_row][1]) g_pad[g_cap_row][1].clear();
    save_pad(g_cap_row); finish_capture();
}
const char *pad_source(int b) {
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "a"; case SDL_GAMEPAD_BUTTON_EAST: return "b";
    case SDL_GAMEPAD_BUTTON_WEST: return "x"; case SDL_GAMEPAD_BUTTON_NORTH: return "y";
    case SDL_GAMEPAD_BUTTON_BACK: return "back"; case SDL_GAMEPAD_BUTTON_START: return "start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "leftstick"; case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "rightstick";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "leftshoulder"; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "rightshoulder";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "dpup"; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "dpdown";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "dpleft"; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "dpright";
    default: return nullptr;
    }
}
void hold(int id, Act a, bool down) {           // directions repeat while held
    if (!down) { g_repeat.erase(id); return; }
    if (g_repeat.count(id)) return;
    g_repeat[id] = SDL_GetTicks() + 380; g_acts.push_back(a);
}

int on_event(void *, const void *p) {
    if (!p) return 0;
    const SDL_Event &e = *(const SDL_Event *)p;
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    if (!g_host) return 0;
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        const SDL_Scancode sc = e.key.scancode; const SDL_Keymod mod = e.key.mod;
        if (!g_open) {
            if (e.key.repeat) return 0;
            const bool open = sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_F10 || (sc == SDL_SCANCODE_L && (mod & SDL_KMOD_CTRL));
            if (!open || (sc == SDL_SCANCODE_F10 && (mod & SDL_KMOD_CTRL))) return 0;
            set_open(true); return 1;
        }
        if (g_cap != C_NONE) {
            if (e.key.repeat) return 1;
            if (sc == SDL_SCANCODE_ESCAPE) { finish_capture(); return 1; }
            if (g_cap == C_KEY && sc > 0 && sc < 512) got_key(sc);
            else if (g_cap == C_HOTKEY) {
                if (sc >= SDL_SCANCODE_LCTRL && sc <= SDL_SCANCODE_RGUI) return 1;   // wait for the real key
                const char *n = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
                if (n && *n && *n != ',') {
                    std::string v;
                    if (mod & SDL_KMOD_CTRL) v += "Ctrl+";
                    if (mod & SDL_KMOD_ALT) v += "Alt+";
                    if (mod & SDL_KMOD_SHIFT) v += "Shift+";
                    g_hot[g_cap_row] = v + n; save_hot(g_cap_row); finish_capture();
                } else note("That key cannot be a shortcut. Try another one.");
            }
            return 1;
        }
        switch (sc) {
        case SDL_SCANCODE_UP: g_acts.push_back(UP); break;
        case SDL_SCANCODE_DOWN: g_acts.push_back(DOWN); break;
        case SDL_SCANCODE_LEFT: g_acts.push_back(LEFT); break;
        case SDL_SCANCODE_RIGHT: g_acts.push_back(RIGHT); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: if (!e.key.repeat) g_acts.push_back(ACCEPT); break;
        case SDL_SCANCODE_ESCAPE: if (!e.key.repeat) set_open(false); break;
        case SDL_SCANCODE_BACKSPACE: if (!e.key.repeat) g_acts.push_back(BACK); break;
        case SDL_SCANCODE_DELETE: if (!e.key.repeat) g_acts.push_back(CLEAR); break;
        case SDL_SCANCODE_TAB: case SDL_SCANCODE_PAGEDOWN: g_acts.push_back(mod & SDL_KMOD_SHIFT ? PREV_TAB : NEXT_TAB); break;
        case SDL_SCANCODE_PAGEUP: g_acts.push_back(PREV_TAB); break;
        case SDL_SCANCODE_F10: if (!e.key.repeat) set_open(false); break;
        default: break;
        }
        return 1;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN; const unsigned bit = 1u << e.gbutton.button;
        const unsigned chord = (1u << SDL_GAMEPAD_BUTTON_BACK) | (1u << SDL_GAMEPAD_BUTTON_LEFT_STICK), before = g_pad_held;
        g_pad_held = down ? g_pad_held | bit : g_pad_held & ~bit;
        if (g_cap == C_PAD && g_open) {
            if (down) if (const char *s = pad_source(e.gbutton.button)) got_pad(s);
            return 1;
        }
        if (down && (g_pad_held & chord) == chord && (before & chord) != chord) { set_open(!g_open); return 1; }
        if (!g_open) return 0;
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: hold(1, UP, down); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: hold(2, DOWN, down); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: hold(3, LEFT, down); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: hold(4, RIGHT, down); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: if (down) { if (g_cap != C_NONE) finish_capture(); else g_acts.push_back(ACCEPT); } break;
        case SDL_GAMEPAD_BUTTON_EAST: if (down) { if (g_cap != C_NONE) finish_capture(); else g_acts.push_back(BACK); } break;
        case SDL_GAMEPAD_BUTTON_WEST: if (down) g_acts.push_back(CLEAR); break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: if (down) g_acts.push_back(PREV_TAB); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: if (down) g_acts.push_back(NEXT_TAB); break;
        case SDL_GAMEPAD_BUTTON_START: if (down) set_open(false); break;
        default: break;
        }
        return 1;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (!g_open) return 0;
        const int v = e.gaxis.value, a = e.gaxis.axis;
        if (g_cap == C_PAD) {
            static const char *const n[] = {"leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger"};
            if (a >= 0 && a < 6 && std::abs(v) > 22000) got_pad(std::string(n[a]) + (v < 0 ? "-" : "+"));
            return 1;
        }
        if (a == SDL_GAMEPAD_AXIS_LEFTX) { hold(5, LEFT, v < -18000); hold(6, RIGHT, v > 18000); }
        if (a == SDL_GAMEPAD_AXIS_LEFTY) { hold(7, UP, v < -18000); hold(8, DOWN, v > 18000); }
        return 1;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        if (!g_open) return 0;
        SDL_Window *w = SDL_GetWindowFromID(e.motion.windowID); const float d = w ? SDL_GetWindowPixelDensity(w) : 1.f;
        g_mx = e.motion.x * d; g_my = e.motion.y * d; g_moved = true; return 1;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (!g_open) return 0;
        if (g_cap == C_KEY) { if (e.button.button >= 1 && e.button.button <= 5) got_key(PSXKB_MOUSE_SC(e.button.button)); return 1; }
        if (g_cap != C_NONE) { finish_capture(); return 1; }
        if (e.button.button == SDL_BUTTON_LEFT) g_click = true;
        if (e.button.button == SDL_BUTTON_RIGHT) g_rclick = true;
        return 1;
    case SDL_EVENT_MOUSE_WHEEL: if (!g_open) return 0; g_wheel += e.wheel.y; return 1;
    case SDL_EVENT_KEY_UP: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_TEXT_INPUT: return g_open ? 1 : 0;
    default: return 0;
    }
}

int is_open(void *) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    if (!g_host) return 0;
    std::vector<std::function<void()>> q; q.swap(g_main);
    for (auto &f : q) f();
    if (g_open) {
        const Uint64 now = SDL_GetTicks();
        for (auto &r : g_repeat) if (now >= r.second) {
            static const Act a[] = {UP, UP, DOWN, LEFT, RIGHT, LEFT, RIGHT, UP, DOWN};
            g_acts.push_back(a[r.first]); r.second = now + 90;
        }
        if (g_cap != C_NONE && now > g_cap_until) finish_capture();
    }
    return g_open ? 1 : 0;
}

// ---------------------------------------------------------------- drawing
ImGuiContext *g_ctx = nullptr;
bool g_gl = false;
Uint64 g_last = 0;
ImFont *g_font = nullptr, *g_bold = nullptr;
float S = 1;                                    // scale: 1 at 720 lines
float g_scroll[T_COUNT];

struct Look { ImU32 bg, side, line, accent, text, dim, sel, ink; };
Look look() {
    if (g_second_game) return {IM_COL32(9, 11, 38, 244), IM_COL32(16, 20, 66, 255), IM_COL32(70, 82, 170, 90), IM_COL32(232, 58, 76, 255),
                               IM_COL32(238, 240, 255, 255), IM_COL32(160, 168, 214, 255), IM_COL32(52, 62, 150, 150), IM_COL32(255, 255, 255, 255)};
    return {IM_COL32(20, 6, 11, 244), IM_COL32(48, 9, 18, 255), IM_COL32(190, 110, 70, 80), IM_COL32(240, 185, 90, 255),
            IM_COL32(255, 246, 232, 255), IM_COL32(205, 170, 150, 255), IM_COL32(130, 28, 44, 150), IM_COL32(32, 6, 10, 255)};
}

struct Frame {
    ImDrawList *d; Look c; ImVec2 a, b;          // content area
    float y, row; int n = 0; std::vector<Act> acts; bool click, rclick, moved; std::string desc;
} F;

void text(ImFont *f, float size, ImVec2 p, ImU32 col, const std::string &s) { F.d->AddText(f, size, p, col, s.c_str()); }
ImVec2 measure(ImFont *f, float size, const std::string &s) { return f->CalcTextSizeA(size, FLT_MAX, 0, s.c_str()); }
bool inside(ImVec2 a, ImVec2 b) { return g_mx >= a.x && g_mx < b.x && g_my >= a.y && g_my < b.y; }

struct Row { bool focus, over, vis; ImVec2 a, b; };
// One line of the page. Takes focus from the mouse and tells where to draw.
Row row(const std::string &label, const std::string &desc, bool enabled = true) {
    Row r; const int i = F.n++;
    r.a = ImVec2(F.a.x, F.y); r.b = ImVec2(F.b.x, F.y + F.row); F.y += F.row + 4 * S;
    r.over = inside(r.a, r.b) && g_my >= F.a.y && g_my < F.b.y && g_cap == C_NONE;
    if (r.over && (F.moved || F.click || F.rclick)) { if (g_focus != i) g_cell = 0; g_focus = i; g_side = false; }
    r.focus = !g_side && g_focus == i;
    r.vis = r.b.y > F.a.y - F.row && r.a.y < F.b.y + F.row;
    if (r.focus) {
        F.desc = desc; F.d->AddRectFilled(r.a, r.b, F.c.sel, 6 * S); F.d->AddRectFilled(r.a, ImVec2(r.a.x + 4 * S, r.b.y), F.c.accent, 2 * S);
        // keep the focused row in view when it was reached with keys
        if (!F.moved) { if (r.a.y < F.a.y) g_scroll[g_tab] -= F.a.y - r.a.y + 8 * S; if (r.b.y > F.b.y) g_scroll[g_tab] += r.b.y - F.b.y + 8 * S; }
    }
    text(g_font, 19 * S, ImVec2(r.a.x + 18 * S, r.a.y + (F.row - 19 * S) / 2 - S), enabled ? F.c.text : F.c.dim, label);
    return r;
}
bool pressed(const Row &r, Act a) { if (!r.focus) return false; for (Act x : F.acts) if (x == a) return true; return false; }

// "< value >"; returns the step asked for.
int stepper(const std::string &label, const std::string &value, const std::string &desc, bool enabled = true) {
    Row r = row(label, desc, enabled);
    const float w = 270 * S, x1 = r.b.x - 12 * S, x0 = x1 - w, cy = (r.a.y + r.b.y) / 2;
    const ImU32 col = enabled ? (r.focus ? F.c.accent : F.c.text) : F.c.dim;
    const ImVec2 m = measure(g_bold, 18 * S, value);
    text(g_bold, 18 * S, ImVec2((x0 + x1 - m.x) / 2, cy - m.y / 2), col, value);
    if (enabled) {
        const float q = 6 * S;
        F.d->AddTriangleFilled(ImVec2(x0 + q * 1.4f, cy - q), ImVec2(x0 + q * 1.4f, cy + q), ImVec2(x0, cy), col);
        F.d->AddTriangleFilled(ImVec2(x1 - q * 1.4f, cy + q), ImVec2(x1 - q * 1.4f, cy - q), ImVec2(x1, cy), col);
    }
    if (!enabled) return 0;
    if (r.over && F.click) return g_mx < (x0 + x1) / 2 && g_mx >= x0 - 12 * S ? -1 : 1;
    int d = 0;
    for (Act a : F.acts) if (r.focus) d += a == LEFT ? -1 : a == RIGHT || a == ACCEPT ? 1 : 0;
    return d;
}
int wrap(int v, int n) { return n > 0 ? ((v % n) + n) % n : 0; }

bool button(const std::string &label, const std::string &desc, bool enabled = true) {
    Row r = row(label, desc, enabled);
    const float cy = (r.a.y + r.b.y) / 2, q = 6 * S, x = r.b.x - 24 * S;
    if (enabled) F.d->AddTriangleFilled(ImVec2(x, cy - q), ImVec2(x + q * 1.4f, cy), ImVec2(x, cy + q), r.focus ? F.c.accent : F.c.dim);
    return enabled && ((r.over && F.click) || pressed(r, ACCEPT));
}
// Destructive actions ask for a second press on the same row.
bool confirmed(const std::string &label, const std::string &ask, const std::string &desc, bool enabled = true) {
    const int id = F.n; const bool armed = g_confirm == id && g_confirm_tab == g_tab;
    const bool hit = button(armed ? ask : label, desc, enabled);
    if (armed && (g_side || g_focus != id)) g_confirm = -1;
    if (!hit) return false;
    if (armed) { g_confirm = -1; return true; }
    g_confirm = id; g_confirm_tab = g_tab; return false;
}

void heading(const std::string &s) {
    F.y += 8 * S; text(g_bold, 15 * S, ImVec2(F.a.x + 2 * S, F.y), F.c.accent, s); F.y += 26 * S;
}
void start_capture(Capture c, int r, int cell) { g_cap = c; g_cap_row = r; g_cap_cell = cell; g_cap_until = SDL_GetTicks() + 8000; }

// A control with one or two binding boxes. 1 = rebind, 2 = clear; cell in *out.
int binding(int id, Capture kind, const std::string &label, const std::string *v, int cells, const std::string &desc, int *out) {
    Row r = row(label, desc);
    const float w = 176 * S, gap = 10 * S; int res = 0;
    if (r.focus) for (Act a : F.acts) {
        if (a == RIGHT) g_cell = std::min(g_cell + 1, cells - 1);
        if (a == LEFT) g_cell = std::max(g_cell - 1, 0);
        if (a == ACCEPT) res = 1;
        if (a == CLEAR) res = 2;
    }
    for (int i = 0; i < cells; ++i) {
        const float x1 = r.b.x - 12 * S - (float)(cells - 1 - i) * (w + gap); const ImVec2 a(x1 - w, r.a.y + 5 * S), b(x1, r.b.y - 5 * S);
        const bool over = r.over && inside(a, b);
        if (over && F.moved) g_cell = i;
        if (over && (F.click || F.rclick)) { g_cell = i; res = F.click ? 1 : 2; }
        const bool cap = g_cap == kind && g_cap_row == id && g_cap_cell == i, f = r.focus && g_cell == i;
        F.d->AddRectFilled(a, b, cap ? F.c.accent : F.c.side, 5 * S);
        F.d->AddRect(a, b, f ? F.c.accent : F.c.line, 5 * S, 0, f ? 2 * S : 1 * S);
        std::string s = cap ? (kind == C_PAD ? "Press a button" : "Press a key") : v[i].empty() ? "-" : v[i];
        float z = 16 * S; ImVec2 m = measure(g_bold, z, s);
        if (m.x > w - 12 * S) { z *= (w - 12 * S) / m.x; m = measure(g_bold, z, s); }
        text(g_bold, z, ImVec2((a.x + b.x - m.x) / 2, (a.y + b.y - m.y) / 2), cap ? F.c.ink : v[i].empty() ? F.c.dim : F.c.text, s);
    }
    *out = g_cell; return res;
}
void group(int i) {
    if (i == 0) heading("DIRECTIONS"); else if (i == PSX_KB_CROSS) heading("BUTTONS");
    else if (i == PSX_KB_L1) heading("SHOULDERS AND STICK CLICKS"); else if (i == PSX_KB_START) heading("START AND SELECT");
    else if (i == PSX_KB_LS_UP) heading("ANALOG STICKS");
}

void settings_apply(const std::function<void(RecompLauncherCSettings &)> &edit) {
    post([edit] { RecompLauncherCSettings s{}; if (!g_host->launcher_settings_get) return; g_host->launcher_settings_get(&s); edit(s); g_host->launcher_settings_apply(&s); });
}

void page_keyboard() {
    const char *help = "Enter or click to change. Delete or right click to clear. The second box is an extra key for the same button.";
    for (int i = 0; i < PSX_KB_COUNT; ++i) {
        group(i);
        const std::string v[2] = {key_label(psx_keybinds_get_button(1, i)), key_label(psx_keybinds_get_button_alt(1, i))};
        const std::string s[2] = {v[0] == "-" ? "" : v[0], v[1] == "-" ? "" : v[1]};
        int c; const int r = binding(i, C_KEY, kBtns[i].label, s, 2, help, &c);
        if (r == 1) start_capture(C_KEY, i, c);
        if (r == 2) set_key(i, c, SDL_SCANCODE_UNKNOWN);
    }
    heading("RESET");
    if (confirmed("Restore default keys", "Press again to restore", "Puts every keyboard control back to its original key."))
        post([] { psx_keybinds_reset_player(1); psx_keybinds_save(); bindings_changed(); note("Default keys restored"); });
}
void page_gamepad() {
    const char *help = "Enter or A to change, then press the new button. Delete or X to clear.";
    heading("STICKS");
    if (int d = stepper("Dead zone", std::to_string(g_deadzone) + "%", "How far a stick must move before the game notices.")) {
        g_deadzone = std::clamp(g_deadzone + d * 5, 0, 60); const int z = g_deadzone;
        settings_apply([z](RecompLauncherCSettings &s) { s.deadzone[0] = z; });
    }
    for (int i = 0; i < PSX_KB_COUNT; ++i) {
        group(i);
        const std::string v[2] = {g_pad[i][0].empty() ? "" : pad_label(g_pad[i][0]), g_pad[i][1].empty() ? "" : pad_label(g_pad[i][1])};
        int c; const int r = binding(i, C_PAD, kBtns[i].label, v, 2, help, &c);
        if (r == 1) start_capture(C_PAD, i, c);
        if (r == 2) { g_pad[i][c].clear(); save_pad(i); }
    }
    heading("RESET");
    if (confirmed("Restore default buttons", "Press again to restore", "Puts every gamepad control back to its original button.")) {
        for (int i = 0; i < PSX_KB_COUNT; ++i) { g_pad[i][0] = kPadDefault[i]; g_pad[i][1].clear(); save_pad(i); }
        note("Default buttons restored");
    }
}
void page_hotkeys() {
    heading("KEYBOARD SHORTCUTS");
    for (int i = 0; i < kHotN; ++i) {
        int c; const int r = binding(i, C_HOTKEY, kHot[i].label, &g_hot[i], 1, "Enter or click to change; Ctrl, Alt and Shift can be combined. Delete or right click to turn it off.", &c);
        if (r == 1) start_capture(C_HOTKEY, i, 0);
        if (r == 2) { g_hot[i].clear(); save_hot(i); }
    }
    heading("RESET");
    if (confirmed("Restore default shortcuts", "Press again to restore", "Fast forward starts turned off, so Tab cannot trigger it by accident.")) {
        for (int i = 0; i < kHotN; ++i) { g_hot[i] = !std::strncmp(kHot[i].key, "Turbo", 5) ? "" : kHot[i].def; save_hot(i); }
        note("Default shortcuts restored");
    }
}

// One of the engine's player settings. Saved at once; most apply at the next start.
using Values = std::vector<Choice>;
const Values kOnOff = {{"false", "Off"}, {"true", "On"}};
Option *pref_find(const char *id) { for (auto &o : g_prefs) if (o.id == id) return &o; return nullptr; }
void pref_save(Option &o, const std::string &v, bool live) {
    o.value = v; const std::string id = o.id, page = g_pref_page[id];
    if (!live) { g_restart = true; note("Saved. It applies the next time the game starts."); }
    post([=] { if (!g_mods || !g_mods->feature_set_option(g_mods->ctx, "psx.runtime.settings", page.c_str(), id.c_str(), v.c_str())) note("That setting could not be saved"); });
}
void pref(const char *id, const char *label, const Values &names, const std::string &desc, int live_setting = 0) {
    Option *o = pref_find(id);
    if (!o) return;
    int cur = -1; for (int i = 0; i < (int)names.size(); ++i) if (names[(size_t)i].value == o->value) cur = i;
    int now = 0; if (live_setting && g_host->session_get && g_host->session_get(live_setting, &now)) cur = now;
    const int d = stepper(label, cur >= 0 ? names[(size_t)cur].label : o->value.empty() ? "Default" : o->value, desc);
    if (!d) return;
    const int n = wrap(cur < 0 ? 0 : cur + d, (int)names.size());
    const bool live = live_setting && g_host->session_set && g_host->session_set(live_setting, n) == 1;
    pref_save(*o, names[(size_t)n].value, live);
}
Values range(double lo, double hi, double step, const char *unit = "", double show = 1) {
    Values v; char a[24], b[24];
    for (int i = 0; lo + i * step <= hi + 1e-9; ++i) { std::snprintf(a, sizeof a, "%g", lo + i * step); std::snprintf(b, sizeof b, "%g%s", (lo + i * step) * show, unit); v.push_back({a, b}); }
    return v;
}
void feature_option(Feature &f, Option &o) {
    int d = 0;
    if (o.type == RECOMP_MOD_OPTION_CHOICE && !o.choices.empty()) {
        int cur = 0; for (int i = 0; i < (int)o.choices.size(); ++i) if (o.choices[(size_t)i].value == o.value) cur = i;
        d = stepper(o.label, o.choices[(size_t)cur].label, o.desc, f.on && !o.disabled);
        if (d) o.value = o.choices[(size_t)wrap(cur + d, (int)o.choices.size())].value;
    } else if (o.type == RECOMP_MOD_OPTION_BOOLEAN) {
        d = stepper(o.label, o.value == "true" ? "On" : "Off", o.desc, f.on && !o.disabled);
        if (d) o.value = o.value == "true" ? "false" : "true";
    } else if (o.type == RECOMP_MOD_OPTION_INTEGER) {
        d = stepper(o.label, o.value, o.desc, f.on && !o.disabled);
        if (d) o.value = std::to_string(std::clamp(std::atoll(o.value.c_str()) + d * o.step, o.lo, o.hi));
    }
    if (!d) return;
    const std::string p = f.pkg, i = f.id, k = o.id, v = o.value;
    post([=] { if (!g_host->mod_set(p.c_str(), i.c_str(), k.c_str(), v.c_str())) { g_restart = true; note("Saved. It applies the next time the game starts."); } });
}
void feature_rows(Feature &f) {
    if (stepper(f.name, f.on ? "On" : "Off", f.desc)) {
        f.on = !f.on; g_restart = true; note("Saved. It applies the next time the game starts.");
        const std::string p = f.pkg, i = f.id; const bool on = f.on;
        post([=] { g_host->mod_set(p.c_str(), i.c_str(), nullptr, on ? "true" : "false"); });
    }
    for (auto &o : f.opts) feature_option(f, o);
}
bool is_fps(const Feature &f) { return f.id == "frame-interpolation"; }

void page_display() {
    PsxHostVideoSettings v{}; g_host->video_get(&v); const PsxHostVideoSettings was = v;
    heading("WINDOW");
    static const char *const fsn[] = {"Windowed", "Borderless", "Exclusive"};
    if (int d = stepper("Screen mode", fsn[std::clamp(v.fullscreen, 0, 2)], "Borderless switches to other windows without a flicker.")) v.fullscreen = wrap(v.fullscreen + d, 3);
    int ws;
    if (g_host->session_get && g_host->session_get(PSX_MENU_SESSION_WINDOW_SCALE, &ws)) {
        const int d = stepper("Window size", std::to_string(ws * 320) + " wide", "Only while the screen mode is Windowed.", g_host->session_enabled(PSX_MENU_SESSION_WINDOW_SCALE) != 0);
        if (d) g_host->session_set(PSX_MENU_SESSION_WINDOW_SCALE, std::clamp(ws + d, 1, 4));
    }
    heading("FRAME RATE");
    for (auto &f : g_features) if (is_fps(f)) feature_rows(f);
    static const int vs[] = {0, 1, -1, 2}; static const char *const vn[] = {"Off", "On", "Adaptive", "Variable refresh"};
    int k = 1; for (int i = 0; i < 4; ++i) if (vs[i] == v.vsync) k = i;
    if (int d = stepper("VSync", vn[k], "On avoids tearing. Frame interpolation may use its own timing instead.")) v.vsync = vs[wrap(k + d, 4)];
    if (std::memcmp(&v, &was, sizeof v)) g_host->video_apply(&v);
    heading("PICTURE");
    static const int scales[] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16}; int at = -1;
    PsxHostVideoSettings r{}; g_host->video_get(&r);
    for (int i = 0; i < 10; ++i) if (r.internal_resolution == PSX_IR_SCALE(scales[i])) at = i;
    if (r.internal_resolution == PSX_IR_NATIVE) at = 0;
    if (int d = stepper("Internal resolution", at < 0 ? "Automatic" : std::to_string(scales[at]) + (at ? "x" : "x (original)"), "Higher is sharper and uses more of the graphics card.")) {
        r = v; r.internal_resolution = PSX_IR_SCALE(scales[at < 0 ? 3 : std::clamp(at + d, 0, 9)]);
        if (g_host->video_apply(&r) & PSX_VIDEO_RESTART_RESOLUTION) { g_restart = true; note("Saved. It applies the next time the game starts."); }
    }
    pref("video.antialiasing_mode", "Antialiasing", {{"off", "Off"}, {"fxaa", "FXAA"}, {"fxaa_hq", "FXAA high"}}, "Smooths jagged edges.", PSX_MENU_SESSION_ANTIALIASING);
    pref("video.texture_filtering", "Texture filtering", {{"nearest", "Original"}, {"bilinear", "Bilinear"}, {"stable", "3D only"}, {"xbr", "xBR"}}, "Bilinear softens textures; xBR rounds pixel art; 3D only leaves menus sharp.");
    pref("video.texture_lod", "Mipmaps", {{"off", "Off"}, {"mipmap", "On"}}, "Less shimmering on distant textures.");
    pref("video.anisotropic_filtering", "Anisotropic filtering", {{"1", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}}, "Clearer floors and walls seen at an angle.");
    pref("video.antialiasing", "Smooth scaling", kOnOff, "Blends pixels when the picture is stretched to the window.");
    pref("video.fmv_filter", "Movie filtering", {{"nearest", "Original"}, {"bilinear", "Smooth"}, {"sharp", "Sharp"}, {"bicubic", "Bicubic"}}, "How movies are enlarged.");
    pref("video.dithering", "Dithering", {{"off", "Off"}, {"on", "Original"}, {"fine", "Fine"}}, "The dotted pattern of the console.", PSX_MENU_SESSION_DITHERING);
    pref("video.upscaler", "FSR upscaling", {{"off", "Off"}, {"fsr1", "On"}}, "Sharpens the picture when the resolution is below the screen's.");
    pref("video.fsr_sharpness", "FSR sharpness", range(0, 100, 10, "%"), "Only with FSR upscaling on.");
    pref("video.bloom", "Bloom", range(0, 2, .1), "A soft glow around bright areas. 0 turns it off.");
    heading("STEADY 3D");
    pref("video.geometry_correction", "Vertex correction", kOnOff, "Stops polygons from wobbling.");
    pref("video.perspective_texturing", "Texture correction", kOnOff, "Stops textures from bending. Works best with vertex correction.");
    heading("OLD TV LOOK");
    pref("video.crt_filter", "Screen model", {{"raw", "Off"}, {"crt", "CRT"}, {"composite", "Composite"}, {"trinitron", "Trinitron"}}, "Colours and shape of an old television.");
    pref("video.scanlines", "Scanlines", kOnOff, "Dark lines between rows of the picture.");
    pref("video.scanline_strength", "Scanline strength", range(0, 1, .1, "%", 100), "How dark the scanlines are.");
}
void page_audio() {
    heading("SOUND");
    if (int d = stepper("Volume", std::to_string(g_volume) + "%", "Volume of the game only.")) {
        g_volume = std::clamp(g_volume + d * 5, 0, 100); const int z = g_volume;
        settings_apply([z](RecompLauncherCSettings &s) { s.volume = z; });
    }
    pref("audio.spu_hq", "Enhanced audio", kOnOff, "A cleaner mix than the original sound chip.");
    pref("audio.buffer_ms", "Audio buffer", range(30, 300, 10, " ms"), "Raise it if the sound crackles. Lower means less delay.");
}
// Every remaining engine setting, for players who want to fine-tune.
void page_advanced() {
    heading("REWIND");
    pref("video.rewind", "Rewind", kOnOff, "Lets the rewind shortcut step back in time. Uses more memory.");
    pref("video.rewind_depth", "Rewind length", {{"50", "Short"}, {"100", "Medium"}, {"150", "Long"}, {"200", "Longest"}}, "How many moments are kept.");
    pref("video.rewind_interval", "Rewind step", {{"1", "Every frame"}, {"4", "4 frames"}, {"8", "8 frames"}, {"12", "12 frames"}, {"15", "15 frames"}}, "Time between two kept moments.");
    heading("STARTUP AND INPUT");
    pref("video.fast_boot", "Skip the console intro", kOnOff, "Goes straight to the game.");
    pref("video.low_latency_input", "Low latency input", kOnOff, "Reads the controls again just before each picture.");
    pref("controller.select_shortcuts", "Select button shortcuts", kOnOff, "Engine shortcuts that hold Select on a gamepad.");
    heading("AUTOMATIC RESOLUTION");
    pref("video.dynamic_resolution", "Automatic resolution", kOnOff, "Lowers the internal resolution when the graphics card cannot keep up.");
    pref("video.supersample", "Supersampling", range(1, 4, .5, "x"), "Renders above the target size and shrinks the result.");
    heading("EXPERT PICTURE SETTINGS");
    pref("video.accurate_blending", "Accurate blending", kOnOff, "Closest to the console for transparent effects.");
    pref("video.fmv_chroma_smoothing", "Movie colour smoothing", kOnOff, "Removes blocky colours in movies.");
    pref("video.texture_window_batching", "Texture window batching", kOnOff, "A speed option. Leave it alone unless textures look wrong.");
    pref("video.pgxp_cpu_mode", "PGXP CPU mode", kOnOff, "Follows 3D precision through more of the game's code.");
    pref("video.pgxp_culling", "PGXP precise culling", kOnOff, "Needs vertex correction.");
    pref("video.pgxp_seam", "PGXP seam correction", {{"off", "Off"}, {"fine", "Fine"}, {"wide", "Wide"}}, "Closes thin gaps between polygons.");
    pref("video.pgxp_depth_buffer", "PGXP depth buffer", kOnOff, "Sorts 3D per pixel. Can break some scenes.");
    pref("video.pgxp_color_correction", "PGXP color correction", kOnOff, "Smoother shading on 3D models.");
    pref("video.pgxp_position_fallback", "PGXP position fallback", kOnOff, "Guesses vertices that could not be followed.");
    pref("video.pgxp_preserve_projection", "PGXP keep projection", kOnOff, "Keeps full precision after projection.");
}
void page_extras() {
    heading("ENGINE ENHANCEMENTS");
    int n = 0;
    for (auto &f : g_features) if (!is_fps(f)) { feature_rows(f); ++n; }
    if (!n) { text(g_font, 18 * S, ImVec2(F.a.x + 18 * S, F.y), F.c.dim, "This game has no other enhancements."); }
}
std::string when(long long t) {
    std::time_t x = (std::time_t)t; std::tm m{}; char b[40];
    if (!t || localtime_s(&m, &x) || !std::strftime(b, sizeof b, "%b %d, %Y  %H:%M", &m)) return "Saved";
    return b;
}
void page_states() {
    const bool ok = g_host->state_available && g_host->state_available();
    heading("SAVE");
    for (int i = 0; i < (int)g_slots.size(); ++i) {
        const std::string name = "Slot " + std::to_string(i + 1), t = g_slots[(size_t)i].used ? when(g_slots[(size_t)i].when) : "Empty";
        const char *desc = "A save state keeps the exact moment. Your normal memory card saves are separate.";
        const bool hit = g_slots[(size_t)i].used ? confirmed("Save to " + name + "     " + t, "Press again to replace " + name, desc, ok) : button("Save to " + name + "     " + t, desc, ok);
        if (hit) post([i] { if (g_host->state_save(i)) set_open(false); else note("Saving is not available right now"); });
    }
    heading("LOAD");
    for (int i = 0; i < (int)g_slots.size(); ++i) if (g_slots[(size_t)i].used) {
        const std::string name = "Slot " + std::to_string(i + 1);
        if (confirmed("Load " + name + "     " + when(g_slots[(size_t)i].when), "Press again to load " + name, "Progress since your last save is lost.", ok))
            post([i] { if (g_host->state_load(i)) set_open(false); else note("That slot could not be loaded"); });
    }
}
void page_game() {
    heading("GAME");
    if (button("Resume", "Back to the game.")) post([] { set_open(false); });
    if (g_have_spanish && stepper("Language", g_spanish ? "Spanish" : "English", "Applies the next time the game starts.")) {
        g_spanish = !g_spanish; g_restart = true; const bool es = g_spanish;
        post([es] { std::vector<std::string> v = {"; es = Spanish, en = original English", es ? "language = es" : "language = en"}; write_lines(g_dir / "language.ini", v); });
        note("Saved. It applies the next time the game starts.");
    }
    if (confirmed("Restart the game", "Press again to restart", g_restart ? "Applies the settings that are waiting. Unsaved progress is lost." : "Starts again from the title. Unsaved progress is lost."))
        post([] { if (g_host->session_set && g_host->session_set(PSX_MENU_SESSION_RESTART_GAME, 1)) { set_open(false); g_host->request_exit(PSX_MENU_EXIT_RELAUNCH); } });
    if (confirmed("Quit to desktop", "Press again to quit", "Unsaved progress is lost.")) post([] { set_open(false); g_host->request_exit(PSX_MENU_EXIT_QUIT); });
}

void fonts() {
    ImGuiIO &io = ImGui::GetIO(); std::error_code ec;
    auto add = [&](const char *n) -> ImFont * {
        const fs::path p = g_dir / "assets" / "fonts" / n;
        return fs::is_regular_file(p, ec) ? io.Fonts->AddFontFromFileTTF(p.string().c_str(), std::round(20 * S)) : nullptr;
    };
    g_font = add("LatoLatin-Regular.ttf"); g_bold = add("LatoLatin-Bold.ttf");
    if (!g_font) g_font = io.Fonts->AddFontDefault();
    if (!g_bold) g_bold = g_font;
}
void drop_gl() {
    if (!g_ctx) return;
    ImGuiContext *prev = ImGui::GetCurrentContext(); ImGui::SetCurrentContext(g_ctx);
    if (g_gl) ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext(g_ctx); ImGui::SetCurrentContext(prev == g_ctx ? nullptr : prev);
    g_ctx = nullptr; g_gl = false; g_font = g_bold = nullptr;
}

void content(int w, int h) {
    F = Frame{}; F.d = ImGui::GetBackgroundDrawList(); F.c = look();
    F.acts.swap(g_acts); F.click = g_click; F.rclick = g_rclick; F.moved = g_moved; g_click = g_rclick = g_moved = false;
    const float W = std::min((float)w - 32 * S, 1080 * S), H = std::min((float)h - 32 * S, 660 * S);
    const ImVec2 o(((float)w - W) / 2, ((float)h - H) / 2), e(o.x + W, o.y + H); const float side = std::min(236 * S, W * .3f);
    F.d->AddRectFilled(ImVec2(0, 0), ImVec2((float)w, (float)h), IM_COL32(0, 0, 0, 120));
    F.d->AddRectFilled(o, e, F.c.bg, 10 * S);
    F.d->AddRectFilled(o, ImVec2(o.x + side, e.y), F.c.side, 10 * S, ImDrawFlags_RoundCornersLeft);
    text(g_bold, 26 * S, ImVec2(o.x + 24 * S, o.y + 24 * S), F.c.text, "Settings");
    text(g_font, 15 * S, ImVec2(o.x + 24 * S, o.y + 56 * S), F.c.dim, "The game is paused");

    // navigation shared by every page
    for (size_t i = 0; i < F.acts.size(); ++i) {
        const Act a = F.acts[i]; const int before = g_tab;
        if (a == PREV_TAB) g_tab = wrap(g_tab - 1, T_COUNT);
        else if (a == NEXT_TAB) g_tab = wrap(g_tab + 1, T_COUNT);
        else if (g_side) {
            if (a == UP) g_tab = wrap(g_tab - 1, T_COUNT);
            if (a == DOWN) g_tab = wrap(g_tab + 1, T_COUNT);
            if (a == BACK) post([] { set_open(false); });
            if (a == RIGHT || a == ACCEPT) { g_side = false; g_focus = 0; g_cell = 0; F.acts.erase(F.acts.begin(), F.acts.begin() + (long long)i + 1); break; }
        } else if (a == BACK) { g_side = true; g_confirm = -1; }
        if (g_tab != before) { g_focus = 0; g_cell = 0; g_confirm = -1; g_scroll[g_tab] = 0; }
    }
    float y = o.y + 92 * S;
    for (int i = 0; i < T_COUNT; ++i) {
        const ImVec2 a(o.x + 12 * S, y), b(o.x + side - 12 * S, y + 42 * S); y += 45 * S;
        if (inside(a, b) && F.click) { g_tab = i; g_side = true; g_focus = 0; g_cell = 0; g_confirm = -1; g_scroll[i] = 0; F.click = false; }
        const bool on = g_tab == i;
        if (on) F.d->AddRectFilled(a, b, g_side ? F.c.accent : F.c.sel, 6 * S);
        else if (inside(a, b)) F.d->AddRectFilled(a, b, F.c.line, 6 * S);
        text(on ? g_bold : g_font, 19 * S, ImVec2(a.x + 14 * S, a.y + 10 * S), on && g_side ? F.c.ink : on ? F.c.text : F.c.dim, kTabs[i]);
    }

    F.a = ImVec2(o.x + side + 22 * S, o.y + 18 * S); F.b = ImVec2(e.x - 22 * S, e.y - 84 * S); F.row = 42 * S;
    float &sc = g_scroll[g_tab]; sc -= g_wheel * 90 * S; g_wheel = 0; sc = std::max(0.f, sc);
    F.y = F.a.y - sc; const float top = F.y;
    F.d->PushClipRect(F.a, F.b, true);
    switch (g_tab) {
    case T_CONTROLS: page_keyboard(); break; case T_GAMEPAD: page_gamepad(); break; case T_HOTKEYS: page_hotkeys(); break;
    case T_DISPLAY: page_display(); break; case T_AUDIO: page_audio(); break; case T_EXTRAS: page_extras(); break; case T_ADVANCED: page_advanced(); break;
    case T_STATES: page_states(); break; default: page_game(); break;
    }
    F.d->PopClipRect();
    const float all = F.y - top, view = F.b.y - F.a.y; sc = std::clamp(sc, 0.f, std::max(0.f, all - view));
    if (all > view) {
        const float hh = view * view / all, yy = F.a.y + (view - hh) * sc / (all - view), x = e.x - 12 * S;
        F.d->AddRectFilled(ImVec2(x, yy), ImVec2(x + 4 * S, yy + hh), F.c.line, 2 * S);
    }
    if (!g_side) for (Act a : F.acts) {
        if (a == UP) { g_focus = wrap(g_focus - 1, F.n); }
        if (a == DOWN) { g_focus = wrap(g_focus + 1, F.n); }
    }
    g_focus = std::clamp(g_focus, 0, std::max(0, F.n - 1));

    F.d->AddLine(ImVec2(F.a.x, e.y - 74 * S), ImVec2(F.b.x, e.y - 74 * S), F.c.line, 1 * S);
    const bool noted = !g_note.empty() && SDL_GetTicks() < g_note_until;
    F.d->AddText(g_font, 16 * S, ImVec2(F.a.x, e.y - 64 * S), noted ? F.c.accent : F.c.text, (noted ? g_note : F.desc).c_str(), nullptr, F.b.x - F.a.x);
    text(g_font, 14 * S, ImVec2(F.a.x, e.y - 24 * S), F.c.dim, "Arrows or D-pad: move     Enter / A: choose     Backspace / B: back     Tab / RB: next page     Esc / Menu: resume");
}

void draw(void *, int w, int h) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    if (!g_open || !g_host || w <= 0 || h <= 0) return;
    const float s = std::clamp(std::min((float)h / 720.f, (float)w / 1112.f), .5f, 4.f);
    if (g_ctx && std::fabs(s - S) > .01f) drop_gl();
    ImGuiContext *prev = ImGui::GetCurrentContext();
    if (!g_ctx) {
        S = s; g_ctx = ImGui::CreateContext(); ImGui::SetCurrentContext(g_ctx); ImGui::GetIO().IniFilename = nullptr; fonts();
    }
    ImGui::SetCurrentContext(g_ctx);
    if (!g_gl) g_gl = ImGui_ImplOpenGL3_Init(nullptr);
    if (g_gl) {
        ImGuiIO &io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)w, (float)h);
        const Uint64 now = SDL_GetTicks(); io.DeltaTime = std::clamp((float)(now - g_last) / 1000.f, .001f, .1f); g_last = now;
        ImGui_ImplOpenGL3_NewFrame(); ImGui::NewFrame(); content(w, h); ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
    ImGui::SetCurrentContext(prev);
}

int attach(void *, void *, void *, const PsxMenuHost *host) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    if (!host || host->abi_version != PSX_MENU_ABI_VERSION || !host->assets_dir) return 0;
    g_host = host; g_dir = fs::path(host->assets_dir).parent_path(); g_restart = false; g_open = false;
    static RecompLauncherCGameInfo gi; gi = RecompLauncherCGameInfo{};
    if (host->launcher_game_info) host->launcher_game_info(&gi);
    g_second_game = gi.name && std::strstr(gi.name, "Persona 2");
    return 1;
}
void detach(void *) {
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    drop_gl(); g_main.clear(); g_open = false; g_host = nullptr;
}
void provider_set_open(void *, int on) { std::lock_guard<std::recursive_mutex> lk(g_mu); set_open(on != 0); }

const PsxMenuProvider kProvider = {PSX_MENU_ABI_VERSION, "philemon", nullptr, attach, on_event, is_open, provider_set_open, draw, detach};

// Debug builds only: "philemon_menu pad <button>" or "axis <n> <value>" plays a gamepad input, "click <x> <y>" a mouse one.
int command(const char *args, char *reply, int cap) {
    if (args && !std::strncmp(args, "prefs ", 6)) {      // "prefs <n>": engine settings from the n-th on, as the menu sees them
        std::lock_guard<std::recursive_mutex> lk(g_mu); std::string r;
        for (size_t i = (size_t)std::max(0, std::atoi(args + 6)); i < g_prefs.size() && (int)(r.size() + 70) < cap; ++i) r += g_prefs[i].id + "=" + g_prefs[i].value + ";";
        return std::snprintf(reply, (size_t)cap, "%s", r.c_str()) >= 0 ? 0 : -1;
    }
    SDL_Event e{}; int a = 0, v = 0; char k[8] = "";
    if (args && std::sscanf(args, "%7s %d %d", k, &a, &v) >= 2) {
        if (!std::strcmp(k, "pad")) { e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; e.gbutton.button = (Uint8)a; e.gbutton.down = true; on_event(nullptr, &e); e.type = SDL_EVENT_GAMEPAD_BUTTON_UP; e.gbutton.down = false; on_event(nullptr, &e); }
        else if (!std::strcmp(k, "click")) { e.type = SDL_EVENT_MOUSE_MOTION; e.motion.x = (float)a; e.motion.y = (float)v; on_event(nullptr, &e); e = SDL_Event{}; e.type = SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button = SDL_BUTTON_LEFT; on_event(nullptr, &e); }
        else if (!std::strcmp(k, "axis")) { e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION; e.gaxis.axis = (Uint8)a; e.gaxis.value = (Sint16)v; on_event(nullptr, &e); }
    }
    std::lock_guard<std::recursive_mutex> lk(g_mu);
    return std::snprintf(reply, (size_t)cap, "open=%d tab=%d side=%d focus=%d cell=%d cap=%d restart=%d", g_open, g_tab, g_side, g_focus, g_cell, g_cap, g_restart) > 0 ? 0 : -1;
}
}  // namespace

extern "C" void philemon_on_bindings_changed(void (*fn)(void)) { listeners().push_back(fn); }

PSX_MOD_CONSTRUCTOR(philemon_register_menu) {
    psx_menu_set_provider(&kProvider);
    (void)psx_mod_register_command("philemon_menu", command);
}
