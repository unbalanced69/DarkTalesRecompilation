/*
 * Dark Tales steady model faces (precise backface test at the polygon
 * emitters).
 *
 * Backs the "dt.enhancement.culling" package. The game culls back faces the
 * libgte way: RTPT projects three corners, NCLIP takes the cross product of
 * their screen positions, MFC2 copies MAC0 to a register and a sign branch
 * skips the polygon (the gouraud-quad emitter at 0x8002CE4C: NCLIP at
 * 0x8002CF34, blez $v1 at 0x8002CF48). Screen positions are whole pixels, so
 * a thin face whose first three corners nearly line up gets a cross product
 * that flips sign from one frame to the next. The cartridge bases in the open
 * revolver cylinder are fans of such slices around a tiny primer ring: on the
 * console, and in this port without the mod, slices blink out and the scene
 * behind shows through.
 *
 * This hooks the sign branch of every polygon emitter in the game's model
 * renderer (0x8002B000-0x80038200, listed in game.toml [recompiler]
 * mod_instruction_sites and below) and, just before the branch, gives the
 * MAC0 copy the sign of the cross product of PGXP's sub-pixel positions of
 * the same three corners. Only when it is safe to: the register still holds
 * the integer cross product of the GTE's current SXY0-2, PGXP has validated
 * positions for all three that truncate to them, no corner is clamped to the
 * GTE's screen limits and none is near the projection plane (2*SZ > H). The
 * magnitude is kept; only a disagreeing sign changes. Everything else in the
 * game, including its other NCLIP uses, keeps the console's integer result.
 *
 * Space budget. The game builds each frame's primitives in one of two fixed
 * draw buffers (72000 bytes each, after the ordering table) and, at the end
 * of the frame, calls SystemError('H', 12) if the upper one ran past its end
 * (check at 0x80019E98; the console halts). The busiest frame of story 1,
 * the Shadeland gate shot, already fills 63096 of them, so drawing faces the
 * console culls can overflow it: unbudgeted precise culling halted the story
 * there. A face is therefore only turned to the front while (a) the faces
 * added this frame stay within DT_CULL_EXTRA_MAX bytes, (b) last frame's own
 * use plus this frame's additions leave DT_CULL_MARGIN bytes, and (c) the
 * buffer has more than DT_CULL_MARGIN bytes left right now. Turning a face to
 * the back only saves space and is never limited.
 *
 * Needs PGXP geometry correction (Settings), which supplies the sub-pixel
 * positions; with it off the hooks find none and change nothing. Netplay
 * clears title mods, so matches keep the console behaviour.
 */
#include "cpu_state.h"
#include "mod_plugins.h"
#include "pgxp.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define DT_CULL_PLUGIN "dt.culling"

/* Branch PC, full instruction word (the register it tests) and the bytes the
 * emitter adds to the draw buffer for that face (its addiu $t9 after the
 * branch; 64 where none was found). */
static const struct { uint32_t pc, word, bytes; } k_sites[] = {
    {0x8002B9F4u, 0x1840001Du, 20u},
    {0x8002BB8Cu, 0x1840001Du, 32u},
    {0x8002BCFCu, 0x18400028u, 28u},
    {0x8002BEC4u, 0x18400028u, 40u},
    {0x8002C080u, 0x1840002Au, 28u},
    {0x8002C240u, 0x18400030u, 40u},
    {0x8002C40Cu, 0x1840002Fu, 28u},
    {0x8002C5DCu, 0x18400035u, 40u},
    {0x8002C7BCu, 0x18400024u, 24u},
    {0x8002C968u, 0x1840002Bu, 40u},
    {0x8002CB20u, 0x18400036u, 36u},
    {0x8002CD40u, 0x18400035u, 52u},
    {0x8002CF48u, 0x1860003Bu, 36u},
    {0x8002D180u, 0x18600039u, 52u},
    {0x8002D384u, 0x18400041u, 36u},
    {0x8002D5ACu, 0x1840004Cu, 52u},
    {0x8002D7D8u, 0x1840001Fu, 20u},
    {0x8002DA54u, 0x18400025u, 32u},
    {0x8002DD10u, 0x18400025u, 28u},
    {0x8002DFF0u, 0x1840002Bu, 40u},
    {0x8002E318u, 0x1840001Fu, 40u},
    {0x8002E4A0u, 0x18400036u, 48u},
    {0x8002E694u, 0x18400035u, 48u},
    {0x8002E8A8u, 0x18600046u, 60u},
    {0x8002EAC8u, 0x1840001Fu, 20u},
    {0x8002EC60u, 0x1840001Eu, 32u},
    {0x8002EDDCu, 0x18400028u, 28u},
    {0x8002EFA4u, 0x18400028u, 40u},
    {0x8002F160u, 0x1840002Du, 28u},
    {0x8002F330u, 0x18400032u, 40u},
    {0x8002F50Cu, 0x1840002Fu, 28u},
    {0x8002F6DCu, 0x18400035u, 40u},
    {0x8002F8D0u, 0x18400025u, 24u},
    {0x8002FA74u, 0x18400031u, 40u},
    {0x8002FC50u, 0x18400036u, 36u},
    {0x8002FE70u, 0x18400035u, 52u},
    {0x80030078u, 0x1860003Fu, 36u},
    {0x800302B8u, 0x18600043u, 52u},
    {0x800304F4u, 0x18400041u, 36u},
    {0x8003071Cu, 0x1840004Cu, 52u},
    {0x8003095Cu, 0x18400018u, 20u},
    {0x80030AD4u, 0x18400019u, 32u},
    {0x80030C58u, 0x18400018u, 28u},
    {0x80030DF8u, 0x18400018u, 40u},
    {0x80030F80u, 0x18400020u, 24u},
    {0x80031114u, 0x18400029u, 40u},
    {0x800312DCu, 0x18600029u, 36u},
    {0x800314B0u, 0x18600029u, 52u},
    {0x8003163Cu, 0x1840001Au, 20u},
    {0x80031884u, 0x1840001Au, 32u},
    {0x80031AE0u, 0x1840001Au, 28u},
    {0x80031D44u, 0x1840001Au, 40u},
    {0x80031FD0u, 0x18400017u, 48u},
    {0x80032134u, 0x18400018u, 68u},
    {0x800322A0u, 0x18400017u, 64u},
    {0x80032418u, 0x18400017u, 84u},
    {0x80032598u, 0x1840001Fu, 56u},
    {0x8003273Cu, 0x1840001Fu, 88u},
    {0x800328ECu, 0x1860001Fu, 80u},
    {0x80032A9Cu, 0x1860001Fu, 112u},
    {0x80032C30u, 0x04410011u, 20u},
    {0x80032E18u, 0x04410011u, 32u},
    {0x80032FD4u, 0x04410011u, 28u},
    {0x800331DCu, 0x04410011u, 40u},
    {0x800333E8u, 0x0441002Du, 28u},
    {0x80033668u, 0x0441002Du, 40u},
    {0x80034A5Cu, 0x0461001Fu, 52u},
    {0x80035430u, 0x1840001Fu, 20u},
    {0x800355D0u, 0x1840001Eu, 32u},
    {0x80035768u, 0x1840002Du, 28u},
    {0x80035930u, 0x18400032u, 40u},
    {0x80035B28u, 0x18400025u, 24u},
    {0x80035CD4u, 0x18400031u, 40u},
    {0x80035EC8u, 0x18600040u, 36u},
    {0x80036108u, 0x18600042u, 52u},
    {0x80036324u, 0x18400018u, 20u},
    {0x8003649Cu, 0x18400019u, 32u},
    {0x80036620u, 0x18400018u, 28u},
    {0x800367C0u, 0x18400018u, 40u},
    {0x80036948u, 0x18400020u, 24u},
    {0x80036AECu, 0x18400029u, 40u},
    {0x80036CACu, 0x1860002Bu, 36u},
    {0x80036E98u, 0x18600029u, 52u},
    {0x80037058u, 0x04410011u, 20u},
    {0x80037238u, 0x04410011u, 32u},
    {0x80037410u, 0x0441002Du, 28u},
    {0x80037688u, 0x0441002Du, 40u},
    {0x800380ACu, 0x0461001Fu, 52u},
};
#define DT_CULL_SITES ((int)(sizeof k_sites / sizeof k_sites[0]))

static uint64_t s_calls, s_precise, s_flips, s_mismatch, s_to_front, s_to_back, s_zero, s_denied;

/* Draw buffers (init at 0x80015D80: stride 0x15A04, primitives from +0x40C4;
 * GetPrimPtr 0x8004E20C reads the cursor at 0x800BC5B8). */
#define DT_PRIM_CURSOR   0x800BC5B8u
#define DT_BUF0          0x8006D5D0u
#define DT_BUF_STRIDE    0x15A04u
#define DT_PRIM_OFFSET   0x40C4u
#define DT_PRIM_CAP      (DT_BUF_STRIDE - DT_PRIM_OFFSET)   /* 72000 */
#define DT_CULL_MARGIN   4096u   /* kept free for primitives after the last hook */
#define DT_CULL_EXTRA_MAX 6144u  /* additions per frame (vanilla peak 63096 + this < cap) */

static int s_buf = -1;              /* draw buffer of the current frame */
static uint32_t s_last_cursor;      /* highest cursor seen this frame */
static uint32_t s_extra, s_prev_extra, s_prev_used, s_peak_used;
static uint64_t s_deny_room, s_deny_cap, s_deny_prev;

/* Room to draw one more face the console would cull; books its cost. */
static int dt_cull_budget(struct CPUState* cpu, uint32_t cost) {
    const uint32_t cur = cpu->read_word(DT_PRIM_CURSOR);
    if (cur < DT_BUF0 + DT_PRIM_OFFSET) return 0;
    const uint32_t buf = (cur - DT_BUF0) / DT_BUF_STRIDE;
    if (buf > 1u) return 0;
    const uint32_t start = DT_BUF0 + buf * DT_BUF_STRIDE + DT_PRIM_OFFSET;
    if (cur < start) return 0;                                  /* in the OT/header: not a cursor */
    const uint32_t end = start + DT_PRIM_CAP;
    if ((int)buf != s_buf || cur < s_last_cursor) {              /* a new frame began */
        if (s_buf >= 0) { s_prev_used = s_last_cursor - (DT_BUF0 + (uint32_t)s_buf * DT_BUF_STRIDE + DT_PRIM_OFFSET); s_prev_extra = s_extra; }
        s_buf = (int)buf; s_extra = 0;
    }
    s_last_cursor = cur;
    if (cur - start > s_peak_used) s_peak_used = cur - start;
    if (cur >= end || end - cur <= DT_CULL_MARGIN + cost) { s_deny_room++; return 0; }
    if (s_extra + cost > DT_CULL_EXTRA_MAX) { s_deny_cap++; return 0; }
    const uint32_t prev_own = s_prev_used > s_prev_extra ? s_prev_used - s_prev_extra : 0;
    if (prev_own + s_extra + cost + DT_CULL_MARGIN > DT_PRIM_CAP) { s_deny_prev++; return 0; }
    s_extra += cost;
    return 1;
}

static int site_index(uint32_t pc) {
    int lo = 0, hi = DT_CULL_SITES - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (k_sites[mid].pc == pc) return mid;
        if (k_sites[mid].pc < pc) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

static void dt_cull_branch(struct CPUState* cpu, uint32_t address) {
    const int site = site_index(address);
    if (site < 0) return;
    const uint32_t word = k_sites[site].word;
    const unsigned reg = (word >> 21) & 31u;
    if (!reg) return;
    s_calls++;
    const uint32_t H = cpu->gte_ctrl[26] & 0xFFFFu;
    int32_t rx[3], ry[3];
    int64_t px[3], py[3];
    for (int i = 0; i < 3; i++) {
        const uint32_t sxy = cpu->gte_data[12 + i];
        rx[i] = (int16_t)(sxy & 0xFFFFu);
        ry[i] = (int16_t)(sxy >> 16);
        if (rx[i] <= -1024 || rx[i] >= 1023 || ry[i] <= -1024 || ry[i] >= 1023) return;
        if (2u * (cpu->gte_data[17 + i] & 0xFFFFu) <= H) return;
        int32_t x16, y16;
        if (!pgxp_get_gte_sxy_checked((uint32_t)i, sxy, 1, &x16, &y16)) return;
        if ((x16 >> 16) != rx[i] || (y16 >> 16) != ry[i]) return;
        px[i] = x16; py[i] = y16;
    }
    const int32_t native = (int32_t)cpu->gpr[reg];
    const int64_t icross = (int64_t)rx[0] * (ry[1] - ry[2]) + (int64_t)rx[1] * (ry[2] - ry[0]) +
                           (int64_t)rx[2] * (ry[0] - ry[1]);
    if (icross != native) { s_mismatch++; return; }   /* not this NCLIP's MAC0 */
    s_precise++;
    const int64_t cross = (px[1] - px[0]) * (py[2] - py[0]) - (py[1] - py[0]) * (px[2] - px[0]);
    const int sp = (cross > 0) - (cross < 0);
    const int sn = (native > 0) - (native < 0);
    if (sp == 0 || sp == sn) return;
    if (sp > 0 && !dt_cull_budget(cpu, k_sites[site].bytes)) { s_denied++; return; }
    if (native == 0) s_zero++;
    if (sp > 0) s_to_front++; else s_to_back++;
    const int32_t mag = native == 0 ? 1 : abs(native);
    cpu->gpr[reg] = (uint32_t)(sp > 0 ? mag : -mag);
    s_flips++;
}

/* Debug server: {"cmd":"mod_cmd","name":"dt_culling"} -> hook counters. */
static int dt_cull_cmd(const char* args, char* reply, int cap) {
    (void)args;
    snprintf(reply, (size_t)cap,
             "{\"sites\":%d,\"calls\":%llu,\"precise\":%llu,\"flips\":%llu,\"mismatch\":%llu,"
             "\"to_front\":%llu,\"to_back\":%llu,\"zero\":%llu,\"denied\":%llu,\"deny_room\":%llu,\"deny_cap\":%llu,\"deny_prev\":%llu,\"peak_used\":%u}",
             DT_CULL_SITES, (unsigned long long)s_calls, (unsigned long long)s_precise,
             (unsigned long long)s_flips, (unsigned long long)s_mismatch, (unsigned long long)s_to_front,
             (unsigned long long)s_to_back, (unsigned long long)s_zero, (unsigned long long)s_denied,
             (unsigned long long)s_deny_room, (unsigned long long)s_deny_cap, (unsigned long long)s_deny_prev,
             (unsigned)s_peak_used);
    return 1;
}

PSX_MOD_CONSTRUCTOR(dt_culling_register) {
    for (int i = 0; i < DT_CULL_SITES; i++)
        (void)psx_mod_register_instruction_plugin(DT_CULL_PLUGIN, k_sites[i].pc, k_sites[i].word,
                                                  dt_cull_branch);
    (void)psx_mod_register_command("dt_culling", dt_cull_cmd);
}
