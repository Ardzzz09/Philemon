/*
 * Persona 2: Eternal Punishment (SLUS-01158) display-rate frame interpolation.
 *
 * The game keeps its native logic and every native image untouched. Between
 * two native presents the framework asks this producer for extra images; each
 * one redraws the NEXT completed frame's GP0 lists with every matched
 * primitive placed between its position in the displayed frame and in that
 * next frame. Nothing is predicted and no guest code runs.
 *
 * Capture: 0x80056604 is the libgpu routine that starts a linked-list GPU DMA
 * (a0 = list head). Every list the game sends during a frame is read from RAM
 * there. Lists made only of E1..E6 commands are the PutDrawEnv packet: they
 * give the draw area/offset of the frame. The record closes at the next VBlank
 * that follows at least one drawing list.
 *
 * Correspondence (persona_fi_core.c, tfi_frame_seal_shapes): a primitive is
 * matched only with one of exactly the same shape (codes, UV, CLUT, page,
 * sprite size); several of one shape pair in emission (address) order. A shape
 * group moves only when both frames hold the same number of them and no
 * vertex jumps more than max_step; otherwise it shows the next frame as is.
 *
 * Safety gates (the image is always the original when any fails):
 *  - only when the displayed image lasted exactly one VBlank and the next one
 *    is already complete (60 fps scenes); 30 fps scenes keep native images;
 *  - same draw-area size, display origin equal to the record's draw origin;
 *  - VRAM uploads inside the lists drop the primitives that sample them.
 */
#include "mod_plugins.h"
#include "cpu_state.h"
#include "presentation_gpu.h"
#include "gpu_render.h"
#include "gpu.h"
#include "gpu_gl_renderer.h"
#include "persona_fi_core.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PKG     "persona2.enhancement.frame-interpolation"
#define FEATURE "frame-interpolation"
#define PLUGIN  "persona2.frame-interpolation"

#define GPU_LL_START 0x80056604u

#define SLOTS 8
enum { SLOT_FREE, SLOT_BUILDING, SLOT_SUBMITTED, SLOT_READY };

typedef struct Slot {
    TfiFrame *frame;
    _Atomic int state;
    uint64_t version;   /* render thread only */
    int pinned;         /* render thread only */
    uint32_t vblank;    /* VBlank count when the record closed */
} Slot;

static Slot s_slots[SLOTS];
static int s_enabled;
static int s_building = -1;
static uint64_t s_seq = 1;
static int s_env_valid;
static TfiEnv s_env;            /* last PutDrawEnv seen (emulation thread) */
static int s_frame_dx, s_frame_dy;
static _Atomic uint32_t s_vblanks;

/* Render thread. */
static int s_disp = -1;          /* slot shown by the last native present */
static int s_disp_x, s_disp_y, s_disp_w, s_disp_h;
static uint64_t s_disp_seq, s_prev_disp_seq;
static int s_disp_single;        /* the shown image follows the previous one (or repeats it) */
static int s_disp_k;             /* presents this image has already been shown */
static int s_img_native;         /* next image was not ready at its first present */
static int s_latch_old = -1, s_latch_new = -1;
static TfiOutput s_out;

static _Atomic uint64_t st_lists, st_records, st_refused, st_snap_ok, st_snap_fail;
static _Atomic uint64_t st_present, st_paired, st_built, st_build_refused, st_gated, st_noenv;
static _Atomic uint64_t st_last_motion, st_last_tris;
static _Atomic uint64_t st_prep, st_r_nodisp, st_r_nonext, st_r_size;
static _Atomic int st_px, st_py, st_pw, st_ph, st_ex, st_ey, st_ew, st_eh, st_rep;

static uint32_t phys(uint32_t a) { return a & 0x1FFFFFFFu; }

static int frame_rate_value(const char *value) {
    static const struct { const char *value; int fps; } choices[] = {
        { "display", 0 }, { "144", 144 }, { "120", 120 }, { "60", 60 }
    };
    for (size_t i = 0; value && i < sizeof choices / sizeof choices[0]; ++i)
        if (!strcmp(value, choices[i].value)) return choices[i].fps;
    return -1;
}

static int frame_rate_changed(const char *option, const char *value) {
    if (!s_enabled || !option || strcmp(option, "frame-rate")) return 0;
    const int fps = frame_rate_value(value);
    return fps >= 0 ? psx_presentation_gpu_set_target_fps(fps) : 0;
}

static _Atomic unsigned st_pair[6];
static _Atomic uint64_t st_why[6]; static _Atomic uint32_t st_badop; static uint32_t s_badpkt[12]; static unsigned s_badn; static uint32_t s_sealw[4]; static unsigned s_sealn;
static _Atomic uint64_t st_seq_old, st_seq_new, st_np_old, st_np_new;
static char s_dump_path[260];
static _Atomic int s_dump_req;
static int stats_command(const char *args, char *reply, int cap) {
    if (args && !strncmp(args, "dump ", 5)) {
        snprintf(s_dump_path, sizeof s_dump_path, "%s", args + 5);
        atomic_store(&s_dump_req, 1);
        return snprintf(reply, (size_t)cap, "dump armed") > 0 ? 0 : -1;
    }
    if (args && !strcmp(args, "why"))
        return snprintf(reply, (size_t)cap, "addr=%llu env=%llu norm=%llu pkt=%llu noenv=%llu seal=%llu badop=%08x n=%u pkt=%08x %08x %08x %08x %08x %08x %08x %08x %08x %08x seal_n=%u seal=%08x %08x %08x %08x",
            (unsigned long long)st_why[0], (unsigned long long)st_why[1], (unsigned long long)st_why[2],
            (unsigned long long)st_why[3], (unsigned long long)st_why[4], (unsigned long long)st_why[5],
            (unsigned)st_badop, s_badn, s_badpkt[0], s_badpkt[1], s_badpkt[2], s_badpkt[3], s_badpkt[4], s_badpkt[5], s_badpkt[6], s_badpkt[7], s_badpkt[8], s_badpkt[9], s_sealn, s_sealw[0], s_sealw[1], s_sealw[2], s_sealw[3]) > 0 ? 0 : -1;
    if (args && !strcmp(args, "pair"))
        return snprintf(reply, (size_t)cap,
            "seq %llu->%llu packets %llu->%llu owners_new=%u owners_old=%u unmatched=%u countdiff=%u bigstep=%u ok=%u",
            (unsigned long long)st_seq_old, (unsigned long long)st_seq_new,
            (unsigned long long)st_np_old, (unsigned long long)st_np_new,
            st_pair[0], st_pair[1], st_pair[2], st_pair[3], st_pair[4], st_pair[5]) > 0 ? 0 : -1;
    return snprintf(reply, (size_t)cap,
        "target_fps=%d lists=%llu records=%llu refused=%llu snap_ok=%llu snap_fail=%llu "
        "present=%llu paired=%llu built=%llu build_refused=%llu gated=%llu noenv=%llu "
        "lerp=%llu still=%llu tris=%llu present_rect=%d,%d,%dx%d rep=%d rec_env=%d,%d,%dx%d prep=%llu nodisp=%llu nonext=%llu size=%llu",
        psx_presentation_gpu_target_fps(),
        (unsigned long long)st_lists, (unsigned long long)st_records,
        (unsigned long long)st_refused, (unsigned long long)st_snap_ok,
        (unsigned long long)st_snap_fail, (unsigned long long)st_present,
        (unsigned long long)st_paired, (unsigned long long)st_built,
        (unsigned long long)st_build_refused, (unsigned long long)st_gated,
        (unsigned long long)st_noenv,
        (unsigned long long)(st_last_motion & 0xFFFF),
        (unsigned long long)(st_last_motion >> 48),
        (unsigned long long)st_last_tris, st_px, st_py, st_pw, st_ph, st_rep, st_ex, st_ey, st_ew, st_eh, (unsigned long long)st_prep, (unsigned long long)st_r_nodisp, (unsigned long long)st_r_nonext, (unsigned long long)st_r_size) > 0 ? 0 : -1;
}

static TfiFrame *building(void) {
    return s_building >= 0 ? s_slots[s_building].frame : NULL;
}

static int acquire_slot(void) {
    for (int i = 0; i < SLOTS; ++i) {
        int expected = SLOT_FREE;
        if (atomic_compare_exchange_strong(&s_slots[i].state, &expected, SLOT_BUILDING))
            return i;
    }
    return -1;
}

static void begin_next_frame(void) {
    s_building = acquire_slot();
    if (s_building >= 0) tfi_frame_begin(s_slots[s_building].frame, s_seq);
    ++s_seq;
}

/* A PutDrawEnv packet: E1..E6 words; Persona 2's also carries the background
 * clear (02 fill, 3 words) and a cache flush (01) / NOPs. *fill gets the index
 * of the fill command, or -1. */
static int parse_env(const uint32_t *w, unsigned n, TfiEnv *env, int *fill) {
    if (!n) return 0;
    int area = 0;
    *fill = -1;
    for (unsigned i = 0; i < n; ++i) {
        const uint32_t op = w[i] >> 24;
        if (op >= 0xE1 && op <= 0xE6) { area |= op >= 0xE3 && op <= 0xE5; continue; }
        if (op == 0x00 || op == 0x01) continue;
        if (op == 0x02 && *fill < 0 && i + 3 <= n) { *fill = (int)i; i += 2; continue; }
        return 0;
    }
    if (*fill >= 0 && !area) return 0;   /* a bare fill is drawing, not an env */
    for (unsigned i = 0; i < n; ++i) {
        if (*fill >= 0 && (i == (unsigned)*fill + 1 || i == (unsigned)*fill + 2)) continue;
        const uint32_t v = w[i], op = v >> 24;
        if (op == 0xE1) env->e1 = v;
        else if (op == 0xE2) env->e2 = v;
        else if (op == 0xE3) { env->clip_x0 = (int)(v & 0x3FF); env->clip_y0 = (int)((v >> 10) & 0x1FF); }
        else if (op == 0xE4) { env->clip_x1 = (int)(v & 0x3FF); env->clip_y1 = (int)((v >> 10) & 0x1FF); }
        else if (op == 0xE5) {
            env->ofs_x = ((int32_t)(v << 21)) >> 21;
            env->ofs_y = ((int32_t)(v << 10)) >> 21;
        }
    }
    return 1;
}

/* Persona draws both buffers with offset 0 and puts the buffer origin in the
 * vertex coordinates. Rewrite them relative to the draw area, so the same
 * primitive has the same coordinates in either buffer; the record's offset
 * becomes the area origin, which draws the very same pixels. */
static uint32_t shift_xy(uint32_t w, int dx, int dy) {
    const int x = ((int32_t)(w << 21)) >> 21, y = ((int32_t)(w << 5)) >> 21;
    return (w & 0xF800F800u) | ((uint32_t)(x - dx) & 0x7FFu) | (((uint32_t)(y - dy) & 0x7FFu) << 16);
}

/* Persona 2 clears the screen with one packet: E3/E4/E5 (area = whole VRAM,
 * offset 0) followed by untextured rectangles. That is the only mix of area
 * words and drawing this accepts; it is placed like any other primitive. */
static int clear_packet(const uint32_t *w, unsigned nwords) {
    for (unsigned i = 0; i < nwords;) {
        const uint32_t op = w[i] >> 24;
        if (op >= 0xE1 && op <= 0xE6) { ++i; continue; }
        if (op == 0x00) { ++i; continue; }
        if ((op & 0xFC) == 0x60) { i += 3; continue; }       /* variable-size flat rect */
        if ((op & 0xE4) == 0x60 && (op & 0x04) == 0) { i += 2; continue; }  /* fixed-size flat rect */
        return 0;
    }
    return 1;
}

static int normalize_packet(uint32_t *w, unsigned nwords, int dx, int dy) {
    /* Walk every packet, even with nothing to shift: area words and copies
     * are only accepted in the known harmless forms below. */
    unsigned i = 0;
    while (i < nwords) {
        const uint32_t op = w[i] >> 24;
        unsigned n = 1;
        if (op >= 0x20 && op < 0x40) {
            const unsigned count = (op & 0x08) ? 4 : 3, tex = (op & 0x04) != 0,
                           gouraud = (op & 0x10) != 0;
            n = 1 + count * (1 + tex) + (gouraud ? count - 1 : 0);
            if (i + n > nwords) return 0;
            unsigned k = i + 1;
            for (unsigned v = 0; v < count; ++v) {
                if (v && gouraud) ++k;
                w[k] = shift_xy(w[k], dx, dy);
                ++k;
                if (tex) ++k;
            }
        } else if (op >= 0x40 && op < 0x60) {
            const unsigned gouraud = (op & 0x10) != 0;
            if (op & 0x08) {
                unsigned k = i + 1, v = 0;
                for (;;) {
                    if (k >= nwords) return 0;
                    if (v && gouraud) { ++k; if (k >= nwords) return 0; }
                    if (v >= 2 && (w[k] & 0xF000F000u) == 0x50005000u) break;
                    w[k] = shift_xy(w[k], dx, dy); ++k; ++v;
                }
                n = k + 1 - i;
            } else {
                n = gouraud ? 4 : 3;
                if (i + n > nwords) return 0;
                w[i + 1] = shift_xy(w[i + 1], dx, dy);
                w[i + (gouraud ? 3 : 2)] = shift_xy(w[i + (gouraud ? 3 : 2)], dx, dy);
            }
        } else if (op >= 0x60 && op < 0x80) {
            const unsigned size = (op >> 3) & 3, tex = (op & 0x04) != 0;
            n = 2 + tex + (size == 0);
            if (i + n > nwords) return 0;
            w[i + 1] = shift_xy(w[i + 1], dx, dy);
        } else if (op >= 0xA0 && op < 0xC0) {
            if (i + 3 > nwords) return 0;   /* CPU->VRAM upload: absolute VRAM */
            const uint32_t w16 = w[i + 2] & 0xFFFFu, h16 = w[i + 2] >> 16;
            const uint32_t wd = ((w16 - 1u) & 0x3FFu) + 1u, ht = ((h16 - 1u) & 0x1FFu) + 1u;
            n = 3u + (unsigned)((wd * ht + 1u) / 2u);
        } else if (op == 0xE1 || op == 0xE2 || op == 0xE6) {
            n = 1;      /* texture page, window, mask: no coordinates */
        } else if ((op == 0xE3 || op == 0xE4 || op == 0xE5) && clear_packet(w, nwords)) {
            /* Persona 2's screen clear: drop the area/offset words from the
             * record (NOP) so its rects fill this frame's own area */
            w[i] = 0; n = 1;
        } else if (op == 0x80 && i + 4 <= nwords && w[i + 1] == w[i + 2]) {
            /* VRAM->VRAM copy onto itself (Persona 2 sends a 2x1 one every
             * frame): no effect, record it as NOPs */
            w[i] = w[i + 1] = w[i + 2] = w[i + 3] = 0; n = 4;
        } else if (op == 0x80 && i + 4 <= nwords) {
            /* texture animation: a copy whose target lies outside both screen
             * buffers (0..319 x 0..479). The record's texture snapshot already
             * holds its result, as for CPU->VRAM uploads; drop it as NOPs. */
            const int x = (int)(w[i + 2] & 0x3FFu), y = (int)((w[i + 2] >> 16) & 0x1FFu);
            const int cw = (int)((((w[i + 3] & 0xFFFFu) - 1u) & 0x3FFu) + 1u);
            const int ch = (int)((((w[i + 3] >> 16) - 1u) & 0x1FFu) + 1u);
            if (x + cw > 1024 || y + ch > 512) return 0;
            if (x < 320 && y < 480) return 0;
            w[i] = w[i + 1] = w[i + 2] = w[i + 3] = 0; n = 4;
        } else if (op >= 0x80) {
            return 0;   /* copies, readbacks, area/offset changes: keep native */
        } else if (op == 0x02) {
            n = 3;      /* fill: absolute VRAM coordinates */
        }
        i += n;
    }
    return 1;
}

static void on_list(CPUState *cpu, uint32_t address) {
    (void)address;
    if (!s_enabled) return;
    atomic_fetch_add(&st_lists, 1);
    TfiFrame *frame = building();
    uint32_t addr = phys(cpu->gpr[4]);
    uint32_t words[256];
    int drew = 0;
    for (unsigned guard = 0; guard < TFI_MAX_PACKETS + 4096; ++guard) {
        if (addr >= 0x200000u) { if (frame) { frame->refuse = 1; atomic_fetch_add(&st_why[0], 1); } break; }
        const uint32_t tag = psx_mod_read_word(0x80000000u | addr);
        const unsigned len = tag >> 24;
        if (len) {
            for (unsigned i = 0; i < len && i < 256; ++i)
                words[i] = psx_mod_read_word(0x80000000u | (addr + 4u + i * 4u));
            TfiEnv env = s_env;
            int fill = -1;
            if (parse_env(words, len < 256 ? len : 256, &env, &fill)) {
                s_env = env;
                s_env_valid = 1;
                if (fill >= 0 && frame) {
                    /* the background clear opens the frame: record it (absolute VRAM) */
                    if (!frame->npackets) {
                        s_frame_dx = s_env.clip_x0 - s_env.ofs_x; s_frame_dy = s_env.clip_y0 - s_env.ofs_y;
                        frame->env = s_env;
                        frame->env.ofs_x = s_env.clip_x0;
                        frame->env.ofs_y = s_env.clip_y0;
                    }
                    if (!tfi_frame_packet(frame, addr, 0, words + fill, 3)) {
                        frame->refuse = 1; atomic_fetch_add(&st_why[3], 1);
                    }
                    drew = 1;
                }
            } else if (frame) {
                const unsigned n = len < 256 ? len : 256;
                const int dx = s_env.clip_x0 - s_env.ofs_x, dy = s_env.clip_y0 - s_env.ofs_y;
                if (!frame->npackets) {
                    s_frame_dx = dx; s_frame_dy = dy;
                    frame->env = s_env;
                    frame->env.ofs_x = s_env.clip_x0;
                    frame->env.ofs_y = s_env.clip_y0;
                } else if (frame->env.clip_x0 != s_env.clip_x0 || frame->env.clip_y0 != s_env.clip_y0 ||
                           frame->env.clip_x1 != s_env.clip_x1 || frame->env.clip_y1 != s_env.clip_y1 ||
                           s_frame_dx != dx || s_frame_dy != dy) {
                    frame->refuse = 1;   /* the draw area changed inside the frame */
                    atomic_fetch_add(&st_why[1], 1);
                }
                if (!normalize_packet(words, n, dx, dy)) {
                    frame->refuse = 1; atomic_fetch_add(&st_why[2], 1); st_badop = words[0];
                    if (!s_badn) { s_badn = n; for (unsigned q = 0; q < 12 && q < n; ++q) s_badpkt[q] = psx_mod_read_word(0x80000000u | (addr + 4u + q * 4u)); }
                } else if (!tfi_frame_packet(frame, addr, 0, words, (uint16_t)n)) {
                    frame->refuse = 1; atomic_fetch_add(&st_why[3], 1);
                }
                drew = 1;
            }
        }
        const uint32_t next = tag & 0xFFFFFFu;
        if (next == 0xFFFFFFu) break;
        addr = next;
    }
    if (drew && frame && !s_env_valid) { frame->refuse = 1; atomic_fetch_add(&st_why[4], 1); }
}

static void on_snapshot(void *user, uint64_t version) {
    Slot *slot = (Slot *)user;
    if (!version) { atomic_fetch_add(&st_snap_fail, 1); atomic_store(&slot->state, SLOT_FREE); return; }
    atomic_fetch_add(&st_snap_ok, 1);
    slot->version = version;
    slot->pinned = 0;
    atomic_store(&slot->state, SLOT_READY);
    /* Keep the four newest ready records plus pinned ones. */
    for (;;) {
        int ready = 0, oldest = -1;
        for (int i = 0; i < SLOTS; ++i) {
            if (atomic_load(&s_slots[i].state) != SLOT_READY) continue;
            ++ready;
            if (s_slots[i].pinned) continue;
            if (oldest < 0 || s_slots[i].frame->seq < s_slots[oldest].frame->seq) oldest = i;
        }
        if (ready <= 4 || oldest < 0) return;
        psx_presentation_gpu_release(s_slots[oldest].version);
        s_slots[oldest].version = 0;
        atomic_store(&s_slots[oldest].state, SLOT_FREE);
    }
}

/* Close the record at the first VBlank after it drew something. */
static void on_vblank(void) {
    const uint32_t vb = atomic_fetch_add(&s_vblanks, 1) + 1;
    if (!s_enabled) return;
    TfiFrame *frame = building();
    if (!frame) { begin_next_frame(); return; }
    if (!frame->npackets) return;
    const int slot = s_building;
    atomic_fetch_add(&st_records, 1);
    const int pre_refused = frame->refuse;
    if (!tfi_frame_seal_shapes(frame)) {
        atomic_fetch_add(&st_refused, 1);
        if (!pre_refused) {
            atomic_fetch_add(&st_why[5], 1);
            if (frame->refuse_packet >= 0) {
                const TfiPacket *rp = &frame->packets[frame->refuse_packet];
                const uint32_t *rw = frame->words + rp->word;
                s_sealn = rp->nwords;
                for (unsigned q = 0; q < 4 && q < rp->nwords; ++q) s_sealw[q] = rw[q];
            }
        }
    }
    s_slots[slot].vblank = vb;
    st_ex = frame->env.clip_x0; st_ey = frame->env.clip_y0;
    st_ew = frame->env.clip_x1 - frame->env.clip_x0 + 1; st_eh = frame->env.clip_y1 - frame->env.clip_y0 + 1;
    atomic_store(&s_slots[slot].state, SLOT_SUBMITTED);
    if (!psx_presentation_gpu_snapshot_async(on_snapshot, &s_slots[slot]))
        atomic_store(&s_slots[slot].state, SLOT_FREE);
    begin_next_frame();
}

/* ---- Render thread ---- */

static void unlatch(void) {
    if (s_latch_old >= 0) s_slots[s_latch_old].pinned = 0;
    if (s_latch_new >= 0) s_slots[s_latch_new].pinned = 0;
    s_latch_old = s_latch_new = -1;
}

static int find_seq(uint64_t seq) {
    for (int i = 0; i < SLOTS; ++i)
        if (atomic_load(&s_slots[i].state) == SLOT_READY && s_slots[i].frame->seq == seq) return i;
    return -1;
}

/* Native present: remember which record is on screen. Keeps the native image. */
static int on_present(void *user, int x, int y, int w, int h, int repeated, int crop[4]) {
    (void)user; (void)crop;
    atomic_fetch_add(&st_present, 1);
    st_px = x; st_py = y; st_pw = w; st_ph = h; st_rep = repeated;
    unlatch();
    int disp = -1;
    for (int i = 0; i < SLOTS; ++i) {
        if (atomic_load(&s_slots[i].state) != SLOT_READY) continue;
        const TfiFrame *f = s_slots[i].frame;
        if (f->env.clip_x0 != x || f->env.clip_y0 != y) continue;
        if (disp < 0 || f->seq > s_slots[disp].frame->seq) disp = i;
    }
    const uint64_t seq = disp >= 0 ? s_slots[disp].frame->seq : 0;
    /* Images may last several VBlanks (Persona 2 runs its field at 30 fps):
     * count the presents of the current image; a new image must be the
     * record right after the previous one. */
    if (seq && seq == s_disp_seq) {
        ++s_disp_k;
    } else {
        s_disp_single = seq && s_disp_seq && seq == s_disp_seq + 1;
        s_disp_k = 0;
        s_img_native = 0;
    }
    s_prev_disp_seq = s_disp_seq;
    s_disp_seq = seq;
    s_disp = disp;
    s_disp_x = x; s_disp_y = y; s_disp_w = w; s_disp_h = h;
    return 0;
}

static uint64_t on_prepare(void *user, double alpha) {
    (void)user;
    atomic_fetch_add(&st_prep, 1);
    if (s_disp < 0 || !s_out.triangles) { atomic_fetch_add(&st_r_nodisp, 1); return 0; }
    if (!s_disp_single || s_img_native) { atomic_fetch_add(&st_gated, 1); return 0; }
    const int nx = find_seq(s_disp_seq + 1);
    if (nx < 0 || atomic_load(&s_slots[s_disp].state) != SLOT_READY) {
        /* not ready when the image first shows: keep this image native for
         * its whole duration, so the motion never jumps mid-image */
        if (s_disp_k == 0) s_img_native = 1;
        atomic_fetch_add(&st_r_nonext, 1);
        return 0;
    }
    const TfiFrame *older = s_slots[s_disp].frame, *newer = s_slots[nx].frame;
    const int dur = (int)(s_slots[nx].vblank - s_slots[s_disp].vblank);
    if (dur < 1 || dur > 4 || s_disp_k >= dur) { atomic_fetch_add(&st_gated, 1); return 0; }
    if (older->env.clip_x1 - older->env.clip_x0 + 1 != s_disp_w ||
        older->env.clip_y1 - older->env.clip_y0 + 1 < s_disp_h) { atomic_fetch_add(&st_r_size, 1); return 0; }
    if (s_latch_old != s_disp || s_latch_new != nx) {
        unlatch();
        s_latch_old = s_disp; s_latch_new = nx;
        s_slots[s_disp].pinned = s_slots[nx].pinned = 1;
    }
    atomic_fetch_add(&st_paired, 1);
    TfiBuildParams params;
    memset(&params, 0, sizeof params);
    params.texture_version = s_slots[nx].version;
    params.display_x = s_disp_x;
    params.display_y = s_disp_y;
    const int filter = gr_texture_filter();
    params.filter = (uint8_t)(filter == 2 ? 0 : (filter < 0 ? 0 : filter > 3 ? 0 : filter));
    params.max_step = 32.0;
    params.basis31 = gl_renderer_accurate_blending() ? 0 : 1;
    /* blend over the image's whole duration: k presents done, plus this one's part */
    const double f = ((double)s_disp_k + tfi_blend_from_alpha(alpha)) / (double)dur;
    if (atomic_load(&s_dump_req) && f > 0.2 && f < 0.8) {
        atomic_store(&s_dump_req, 0);
        FILE *fp = fopen(s_dump_path, "w");
        const double fs[3] = { 0.0, f, 1.0 };
        for (int k = 0; fp && k < 3; ++k) {
            if (!tfi_build(older, newer, fs[k], &params, &s_out)) { fprintf(fp, "F %f refused\n", fs[k]); continue; }
            fprintf(fp, "F %f %u lerp=%u still=%u\n", fs[k], s_out.triangle_count, s_out.lerp, s_out.still);
            for (uint32_t t = 0; t < s_out.triangle_count; ++t) {
                const PsxPresentationTriangle *tr = &s_out.triangles[t];
                fprintf(fp, "%.2f %.2f %.2f %.2f %.2f %.2f %.3f %.3f %.3f\n",
                    tr->vertices[0].x, tr->vertices[0].y, tr->vertices[1].x, tr->vertices[1].y,
                    tr->vertices[2].x, tr->vertices[2].y, tr->vertices[0].color[0],
                    tr->vertices[0].color[1], tr->vertices[0].color[2]);
            }
        }
        if (fp) fclose(fp);
    }
    if (!tfi_build(older, newer, f, &params, &s_out)) {
        atomic_fetch_add(&st_build_refused, 1);
        return 0;
    }
    if (!psx_presentation_gpu_render(s_out.triangles, s_out.triangle_count,
                                     s_out.materials, s_out.material_count)) {
        atomic_fetch_add(&st_build_refused, 1);
        return 0;
    }
    atomic_fetch_add(&st_built, 1);
    {
        static unsigned dbg_tick;
        if ((++dbg_tick & 31) == 0) {
            unsigned o[6];
            tfi_debug_pair(older, newer, params.max_step, o);
            for (int i = 0; i < 6; ++i) st_pair[i] = o[i];
            st_seq_old = older->seq; st_seq_new = newer->seq;
            st_np_old = older->npackets; st_np_new = newer->npackets;
        }
    }
    atomic_store(&st_last_tris, s_out.triangle_count);
    atomic_store(&st_last_motion, (uint64_t)s_out.lerp | ((uint64_t)s_out.still << 48));
    return psx_presentation_gpu_output_version();
}

/* ---- Lifecycle ---- */

static int allocate(void) {
    if (s_out.triangles) return 1;
    for (int i = 0; i < SLOTS; ++i) {
        if (!s_slots[i].frame) s_slots[i].frame = (TfiFrame *)calloc(1, sizeof(TfiFrame));
        if (!s_slots[i].frame) return 0;
    }
    s_out.triangle_cap = TFI_MAX_TRIANGLES;
    s_out.material_cap = TFI_MAX_TRIANGLES;
    s_out.triangles = (PsxPresentationTriangle *)calloc(s_out.triangle_cap, sizeof *s_out.triangles);
    s_out.materials = (PsxPresentationMaterial *)calloc(s_out.material_cap, sizeof *s_out.materials);
    if (!s_out.triangles || !s_out.materials) {
        free(s_out.triangles); free(s_out.materials);
        s_out.triangles = NULL; s_out.materials = NULL;
        return 0;
    }
    return 1;
}

static void persona_fi_deactivate(void) {
    if (!s_enabled) return;
    s_enabled = 0;
    psx_presentation_gpu_set_native_display_rate(0);
    psx_presentation_gpu_set_display_rate(NULL);
    psx_presentation_gpu_set_provider(NULL, NULL);
    unlatch();
    for (int i = 0; i < SLOTS; ++i) {
        if (atomic_load(&s_slots[i].state) == SLOT_READY && s_slots[i].version)
            psx_presentation_gpu_release(s_slots[i].version);
        s_slots[i].version = 0;
        s_slots[i].pinned = 0;
        atomic_store(&s_slots[i].state, SLOT_FREE);
    }
    s_building = -1;
    s_disp = -1;
}

static void persona_fi_activate(void) {
    if (!allocate()) {
        fprintf(stderr, "persona2: frame interpolation could not allocate its records\n");
        return;
    }
    s_enabled = 1;
    s_building = -1;
    s_env_valid = 0;
    s_disp = -1;
    s_disp_seq = s_prev_disp_seq = 0;
    psx_presentation_gpu_set_provider(on_present, NULL);
    psx_presentation_gpu_set_display_rate(on_prepare);
    psx_presentation_gpu_set_native_display_rate(1);
    char value[32];
    int fps = 120;
    if (psx_mod_option_value(PKG, FEATURE, "frame-rate", value, sizeof value)) {
        const int selected = frame_rate_value(value);
        if (selected >= 0) fps = selected;
    }
    (void)psx_presentation_gpu_set_target_fps(fps);
    begin_next_frame();
    fprintf(stdout, "persona2: frame interpolation active (target %d)\n", fps);
}

static void persona_fi_restore(void) {
    if (!s_enabled) return;
    s_seq += 2;
    s_env_valid = 0;
    if (s_building >= 0) {
        atomic_store(&s_slots[s_building].state, SLOT_FREE);
        s_building = -1;
    }
    begin_next_frame();
}

PSX_MOD_CONSTRUCTOR(persona_register_frame_interp_plugin) {
    (void)psx_mod_register_activation_plugin(PLUGIN, persona_fi_activate);
    (void)psx_mod_register_session_reset_plugin(PLUGIN, persona_fi_deactivate);
    (void)psx_mod_register_savestate_plugin(PLUGIN, persona_fi_restore);
    (void)psx_mod_register_option_changed_plugin(PLUGIN, frame_rate_changed);
    (void)psx_mod_register_vblank_plugin(PLUGIN, on_vblank);
    (void)psx_mod_register_command("persona2_fi_stats", stats_command);
    (void)psx_mod_register_function_entry_plugin(PLUGIN, GPU_LL_START, on_list);
}
