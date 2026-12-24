/*
 * Persona (SLUS-00339) button prompts.
 *
 * The game's messages name pad buttons with the console's symbols. This mod
 * shows the control that is really bound instead: Xbox names when the last
 * input came from a gamepad, keys when it came from the keyboard. No game
 * text is stored here; a message is copied from the player's own running game,
 * with only the button tokens rewritten.
 *
 * 0x80067D54 (field overlay) starts a message: a0 points at its first text
 * byte and the text runs to FF 02 or FF 01. The script keeps its own position
 * and only passes this pointer, so pointing a0 at another copy changes nothing
 * else. Copies go to a ring in the upper part of the 8 MB RAM map, which the
 * game (made for 2 MB) never touches. Other overlays loaded at the same
 * address are told apart by code signature.
 */
#include "mod_plugins.h"
#include "cpu_state.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "philemon_menu.h"

#define PLUGIN "persona.button-prompts"
#define MSG_START 0x80067D54u
#define RING_BASE 0x80400000u
#define RING_SIZE 0x00100000u
#define MAX_MSG   4000u
#define OUT_CAP   8192u

static int s_ready;
static uint32_t s_ring;          /* next free offset in the ring */
static int s_last_pad = -1;      /* -1 unknown, 0 keyboard, 1 gamepad */
static unsigned long long st_calls, st_buttons;

/* Index: 0 cross, 1 circle, 2 square, 3 triangle, 4 L1, 5 R1, 6 L2, 7 R2. */
static char s_pad_name[8][16] = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT" };
static char s_key_name[8][16] = { "X", "S", "Z", "A", "Q", "W", "E", "R" };

/* ---- glyph encoding ---------------------------------------------------- */

static int glyph_of(char ch) {
    if (ch >= 'a' && ch <= 'z') return 0x31 + (ch - 'a');
    if (ch >= 'A' && ch <= 'Z') return 0xA6 + (ch - 'A');
    if (ch >= '0' && ch <= '9') return 0xC0 + (ch - '0');
    if (ch == ' ') return 0x00;
    if (ch == '[') return 0x6E;
    if (ch == ']') return 0x6F;
    if (ch == '-') return 0xCC;
    if (ch == '/') return 0xCA;
    return -1;
}

static unsigned put_text(uint8_t *out, unsigned at, unsigned cap, const char *s) {
    for (; *s && at + 2 < cap; ++s) {
        const int g = glyph_of(*s);
        if (g < 0) continue;
        if (g >= 0x80) out[at++] = 0x80;
        out[at++] = (uint8_t)g;
    }
    return at;
}

/* ---- device detection ---------------------------------------------------- */

static void poll_device(void) {
    int pad = -1;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count && pad < 0; ++i) {
        SDL_Gamepad *g = SDL_GetGamepadFromID(ids[i]);
        if (!g) continue;
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
            if (SDL_GetGamepadButton(g, (SDL_GamepadButton)b)) { pad = 1; break; }
        for (int a = 0; pad < 0 && a < SDL_GAMEPAD_AXIS_COUNT; ++a) {
            const int v = SDL_GetGamepadAxis(g, (SDL_GamepadAxis)a);
            if (v > 16000 || v < -16000) pad = 1;
        }
    }
    if (pad < 0) {
        int n = 0;
        const bool *keys = SDL_GetKeyboardState(&n);
        for (int k = 0; keys && k < n; ++k)
            if (keys[k]) { pad = 0; break; }
    }
    if (pad >= 0) s_last_pad = pad;
    else if (s_last_pad < 0) s_last_pad = count > 0 ? 1 : 0;
    SDL_free(ids);
}

static void on_vblank(void) {
    static unsigned tick;
    if (s_ready && (++tick & 3) == 0) poll_device();
}

/* ---- binding names --------------------------------------------------------- */

static void trim(char *s) {
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    char *b = s;
    while (*b && isspace((unsigned char)*b)) ++b;
    if (b != s) memmove(s, b, strlen(b) + 1);
}

static void read_ini(const char *path, const char *section, int keyboard) {
    static const char *keys[8] = { "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2" };
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256], cur[64] = "";
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') { snprintf(cur, sizeof cur, "%s", line); continue; }
        if (strcmp(cur, section)) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim(k); trim(v);
        char *comma = strchr(v, ',');
        if (comma) { *comma = 0; trim(v); }
        for (int i = 0; i < 8; ++i) {
            if (strcmp(k, keys[i])) continue;
            char name[16] = "";
            if (keyboard) {
                if (!strcmp(v, "None") || !v[0]) break;
                snprintf(name, sizeof name, "%s", !strcmp(v, "Return") ? "Enter" : v);
            } else {
                static const struct { const char *sdl, *label; } map[] = {
                    { "a", "A" }, { "b", "B" }, { "x", "X" }, { "y", "Y" },
                    { "leftshoulder", "LB" }, { "rightshoulder", "RB" },
                    { "lefttrigger", "LT" }, { "righttrigger", "RT" },
                    { "back", "View" }, { "start", "Menu" } };
                for (size_t m = 0; m < sizeof map / sizeof map[0]; ++m) {
                    const size_t l = strlen(map[m].sdl);
                    if (!strncmp(v, map[m].sdl, l) && (v[l] == 0 || v[l] == '+'))
                        snprintf(name, sizeof name, "%s", map[m].label);
                }
                if (!name[0]) break;
            }
            snprintf(keyboard ? s_key_name[i] : s_pad_name[i], 16, "%s", name);
            break;
        }
    }
    fclose(f);
}

/* ---- message rewrite ------------------------------------------------------- */

static int stats_command(const char *args, char *reply, int cap) {
    (void)args;
    return snprintf(reply, (size_t)cap, "ready=%d calls=%llu buttons=%llu device=%s pad=%s/%s/%s/%s keys=%s/%s/%s/%s",
        s_ready, st_calls, st_buttons, s_last_pad == 1 ? "gamepad" : s_last_pad == 0 ? "keyboard" : "unknown",
        s_pad_name[0], s_pad_name[1], s_pad_name[2], s_pad_name[3],
        s_key_name[0], s_key_name[1], s_key_name[2], s_key_name[3]) > 0 ? 0 : -1;
}

static uint8_t rb(uint32_t a) {
    const uint32_t w = psx_mod_read_word(a & ~3u);
    return (uint8_t)(w >> ((a & 3u) * 8u));
}

/* Button token at s[i]: returns its prompt index and sets *len, or -1. */
static int button_at(const uint8_t *s, unsigned n, unsigned i, unsigned *len) {
    if (i + 1 >= n || s[i] != 0x80) return -1;
    switch (s[i + 1]) {
    case 0xE3: *len = 2; return 0;
    case 0xEA: *len = 2; return 1;
    case 0xEC: *len = 2; return 2;
    case 0xEE: *len = 2; return 3;
    }
    /* L1 L2 R1 R2 (80 B1|B7 80 C1|C2), not inside a longer word or number */
    if (i + 3 < n && (s[i + 1] == 0xB1 || s[i + 1] == 0xB7) && s[i + 2] == 0x80 &&
        (s[i + 3] == 0xC1 || s[i + 3] == 0xC2) &&
        !(i + 5 < n && s[i + 4] == 0x80 && s[i + 5] >= 0xC0 && s[i + 5] <= 0xC9) &&
        !(i >= 2 && s[i - 2] == 0x80 && s[i - 1] >= 0xA6 && s[i - 1] <= 0xBF) &&
        !(i >= 1 && s[i - 1] >= 0x31 && s[i - 1] <= 0x4A)) {
        *len = 4;
        return (s[i + 1] == 0xB1 ? 4 : 5) + (s[i + 3] == 0xC2 ? 2 : 0);
    }
    return -1;
}

static void on_message(CPUState *cpu, uint32_t address) {
    (void)address;
    if (!s_ready) return;
    if (psx_mod_read_word(MSG_START + 0x04u) != 0x3C03800Eu ||
        psx_mod_read_word(MSG_START + 0x10u) != 0xAC241E58u) return;
    ++st_calls;
    const uint32_t p = cpu->gpr[4];
    if ((p & 0xFF000000u) != 0x80000000u || (p & 0x00FFFFFFu) >= 0x200000u) return;

    static uint8_t src[MAX_MSG + 8], out[OUT_CAP];
    unsigned n = 0;
    for (;;) {
        if (n >= MAX_MSG) return;
        const uint8_t b = rb(p + n);
        if (b == 0xFF && rb(p + n + 1) == 0x01) break;   /* ends without a wait (choices) */
        if (b == 0xFF && rb(p + n + 1) == 0x02) {
            /* FF 02 FF 04: the same message goes on, on a new page */
            const uint8_t nx = rb(p + n + 3);
            if (rb(p + n + 2) != 0xFF || (nx != 0x04 && nx != 0x03)) break;
            /* FF 02 FF 04: new page; FF 02 FF 03: next line after the button */
            const uint8_t page[4] = { 0xFF, 0x02, 0xFF, nx };
            for (int k = 0; k < 4; ++k) src[n++] = page[k];
            continue;
        }
        src[n++] = b;
    }
    /* Only endings whose continuation we know: FF 02 FF 01 (wait, close) or
     * FF 01 (close, choices follow). Anything else stays as the original. */
    const int known_end = rb(p + n) == 0xFF &&
        (rb(p + n + 1) == 0x01 || (rb(p + n + 1) == 0x02 && rb(p + n + 2) == 0xFF && rb(p + n + 3) == 0x01));
    if (!known_end) return;

    /* Copy token by token, rewriting button names for the device in use. */
    unsigned o = 0, buttons = 0;
    const int pad = s_last_pad == 1;
    for (unsigned i = 0; i < n && o + 24 < OUT_CAP;) {
        unsigned tl = 0;
        const int b = button_at(src, n, i, &tl);
        if (b >= 0) {
            const char *name = pad ? s_pad_name[b] : s_key_name[b];
            if (b < 4) { out[o++] = 0x6E; o = put_text(out, o, OUT_CAP, name); out[o++] = 0x6F; }
            else o = put_text(out, o, OUT_CAP, name);
            i += tl; ++buttons;
            continue;
        }
        unsigned k = 1;
        if (src[i] == 0xFF && i + 1 < n) {
            const uint8_t c = src[i + 1];
            /* codes with one argument byte: pause, portrait, names, ... */
            k = (c == 0x05 || c == 0x06 || c == 0x07 || c == 0x08 || c == 0x0E ||
                 c == 0x0F || c == 0x11 || c == 0x12) ? 3 : 2;
        }
        else if (src[i] == 0x80) k = 2;
        for (unsigned j = 0; j < k && i < n; ++j) out[o++] = src[i++];
    }
    if (!buttons) return;
    ++st_buttons;

    if (s_ring + o + 8 > RING_SIZE) s_ring = 0;
    const uint32_t start = RING_BASE + s_ring;
    uint32_t dst = start;
    for (unsigned i = 0; i < o; ++i) psx_mod_write_byte(dst++, out[i]);
    /* The message ends as the original does: FF 02 (wait for the button)
     * followed by its closing code, normally FF 01. */
    psx_mod_write_byte(dst++, 0xFF);
    psx_mod_write_byte(dst++, rb(p + n + 1));
    psx_mod_write_byte(dst++, rb(p + n + 2));
    psx_mod_write_byte(dst++, rb(p + n + 3));
    s_ring = (s_ring + o + 4 + 3u) & ~3u;
    cpu->gpr[4] = start;
}

/* the in-game menu changed a control: the prompts follow it */
static void reload_names(void) {
    read_ini("keybinds.ini", "[player1]", 1);
    read_ini("input.ini", "[mapping]", 0);
}

static void activate(void) {
    if (!psx_mod_set_main_ram_8mb(1)) {
        fprintf(stderr, "persona: button prompts need the 8 MB RAM map; the original symbols stay\n");
        return;
    }
    reload_names();
    s_ring = 0;
    s_ready = 1;
}

static void reset(void) { s_ring = 0; }

PSX_MOD_CONSTRUCTOR(persona_register_button_prompts) {
    philemon_on_bindings_changed(reload_names);
    (void)psx_mod_register_activation_plugin(PLUGIN, activate);
    (void)psx_mod_register_session_reset_plugin(PLUGIN, reset);
    (void)psx_mod_register_vblank_plugin(PLUGIN, on_vblank);
    (void)psx_mod_register_command("persona_prompts", stats_command);
    (void)psx_mod_register_function_entry_plugin(PLUGIN, MSG_START, on_message);
}
