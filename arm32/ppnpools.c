/*
 * ppnpools.c - iPhone 4S iOS 5 iBoot/iBEC: single-CE FMI and iOS 6 pool partitions
 *
 * This file is part of kairos.
 *
 * kairos is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * kairos is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with kairos.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "include/patchers.h"

/* Keeps every BL from a site to the cave in range. */
#define MAX_IMAGE 0x1000000

/* Major-1 PTAB entry flags: iOS 6 on-NAND format, absent from iOS 5 code. */
#define FLAG_SLICE 0x2u
#define FLAG_POOL  0x8u

struct image { uint8_t *data; size_t size; };

#define refuse(...) \
    do { printf("ib32_patch_ppn_pools: "); printf(__VA_ARGS__); putchar('\n'); return -1; } while (0)
#define need(cond, ...) \
    do { if (!(cond)) refuse(__VA_ARGS__); } while (0)

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void wr16(uint8_t *p, uint16_t value) { p[0] = (uint8_t)value; p[1] = (uint8_t)(value >> 8); }
static uint16_t hw(const struct image *im, size_t off) { return rd16(im->data + off); }

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Per halfword: "hhhh", "hhhh/mmmm" (masked) or "." (any nibble). */
#define MAX_HALVES 48

struct pattern {
    size_t length;
    uint16_t value[MAX_HALVES], mask[MAX_HALVES];
};

static int parse(const char *text, struct pattern *p)
{
    p->length = 0;
    while (*text) {
        uint32_t value = 0, mask = 0;
        if (*text == ' ') { text++; continue; }
        if (p->length == MAX_HALVES) return -1;
        for (int i = 0; i < 4; i++, text++) {
            int digit = *text == '.' ? 0 : hex_digit(*text);
            if (digit < 0) return -1;
            value = value << 4 | (uint32_t)digit;
            mask = mask << 4 | (*text == '.' ? 0u : 0xfu);
        }
        if (*text == '/') {
            text++;
            mask = 0;
            for (int i = 0; i < 4; i++, text++) {
                int digit = hex_digit(*text);
                if (digit < 0) return -1;
                mask = mask << 4 | (uint32_t)digit;
            }
        }
        if (*text && *text != ' ') return -1;
        p->value[p->length] = (uint16_t)(value & mask);
        p->mask[p->length++] = (uint16_t)mask;
    }
    return p->length ? 0 : -1;
}

static int compile_pattern(const char *text, struct pattern *p)
{
    need(parse(text, p) == 0, "internal error: malformed pattern \"%s\"", text);
    return 0;
}

static int pattern_at(const struct image *im, size_t off, const struct pattern *p)
{
    if (off > im->size || 2 * p->length > im->size - off) return 0;
    for (size_t i = 0; i < p->length; i++)
        if ((hw(im, off + 2 * i) & p->mask[i]) != p->value[i]) return 0;
    return 1;
}

static size_t find_pattern(const struct image *im, size_t start, size_t end, const struct pattern *p,
                           size_t *hits, size_t max)
{
    size_t count = 0;
    if (end > im->size) end = im->size;
    for (size_t off = start + (start & 1); off < end && end - off >= 2 * p->length; off += 2) {
        if (!pattern_at(im, off, p)) continue;
        if (count < max) hits[count] = off;
        count++;
    }
    return count;
}

static int find_once(const struct image *im, const char *what, const char *text, size_t *at)
{
    struct pattern p;
    size_t count;
    if (compile_pattern(text, &p)) return -1;
    count = find_pattern(im, 0, im->size, &p, at, 1);
    need(count == 1, "%s found %zu times, expected once", what, count);
    return 0;
}

static int expect_at(const struct image *im, size_t off, const char *what, const char *text)
{
    struct pattern p;
    if (compile_pattern(text, &p)) return -1;
    need(pattern_at(im, off, &p), "%s not found where expected", what);
    return 0;
}

/* Branch targets are file offsets; one below 0 wraps and fails later checks. */
struct mem { unsigned rt, rn, imm; };
struct add_lsl { unsigned rd, rn, rm, shift; };

static struct mem decode_ldr_w(const struct image *im, size_t off)
{
    unsigned second = hw(im, off + 2);
    struct mem m = { second >> 12, hw(im, off) & 0xfu, second & 0xfffu };
    return m;
}

static struct mem decode_ldr(const struct image *im, size_t off)
{
    unsigned h = hw(im, off);
    struct mem m = { h & 7, h >> 3 & 7, (h >> 6 & 0x1f) * 4 };
    return m;
}

static struct add_lsl decode_add_lsl(const struct image *im, size_t off)
{
    unsigned second = hw(im, off + 2);
    struct add_lsl a = { second >> 8 & 0xf, hw(im, off) & 0xfu, second & 0xf,
                         (second >> 12 & 7) << 2 | (second >> 6 & 3) };
    return a;
}

static uint32_t decode_modified_imm(const struct image *im, size_t off)
{
    static const uint32_t repeat[4] = { 1, 0x00010001, 0x01000100, 0x01010101 };
    unsigned first = hw(im, off), second = hw(im, off + 2);
    uint32_t imm12 = (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | (second & 0xff);
    uint32_t byte = imm12 & 0xff, unrotated = 0x80 | (imm12 & 0x7f), rot = imm12 >> 7;
    if (imm12 >> 10 == 0) return byte * repeat[imm12 >> 8 & 3];
    return unrotated >> rot | unrotated << (32 - rot);
}

static unsigned rdn_hi(unsigned h) { return (h & 7) | (h >> 4 & 8); }
static unsigned rm_hi(unsigned h) { return h >> 3 & 0xf; }

static size_t bcond_target(const struct image *im, size_t off)
{
    uint32_t imm = hw(im, off) & 0xff;
    return off + 4 + 2 * imm - (imm & 0x80 ? 0x200u : 0u);
}

static size_t b16_target(const struct image *im, size_t off)
{
    uint32_t imm = hw(im, off) & 0x7ff;
    return off + 4 + 2 * imm - (imm & 0x400 ? 0x1000u : 0u);
}

static size_t cbz_target(const struct image *im, size_t off)
{
    uint32_t h = hw(im, off);
    return off + 4 + ((h >> 9 & 1) << 6 | (h >> 3 & 0x1f) << 1);
}

static int thumb_branch(uint8_t out[4], uint32_t from, uint32_t to, int link)
{
    int32_t delta = (int32_t)(to - (from + 4));
    if (delta & 1 || delta < -(1 << 24) || delta >= (1 << 24)) return -1;
    uint32_t value = (uint32_t)delta;
    uint32_t s = value >> 24 & 1, i1 = value >> 23 & 1, i2 = value >> 22 & 1;
    uint32_t j1 = (i1 ^ 1) ^ s, j2 = (i2 ^ 1) ^ s;
    wr16(out, (uint16_t)(0xf000 | s << 10 | (value >> 12 & 0x3ff)));
    wr16(out + 2, (uint16_t)((link ? 0xd000 : 0x9000) | j1 << 13 | j2 << 11 | (value >> 1 & 0x7ff)));
    return 0;
}

static int thumb_branch_target(const uint8_t insn[4], uint32_t from, uint32_t *to, int *link)
{
    uint32_t first = rd16(insn), second = rd16(insn + 2);
    if ((first & 0xf800) != 0xf000) return -1;
    if ((second & 0xd000) != 0xd000 && (second & 0xd000) != 0x9000) return -1;
    uint32_t s = first >> 10 & 1, j1 = second >> 13 & 1, j2 = second >> 11 & 1;
    uint32_t i1 = (j1 ^ s) ^ 1, i2 = (j2 ^ s) ^ 1;
    uint32_t value = s << 24 | i1 << 23 | i2 << 22 | (first & 0x3ff) << 12 | (second & 0x7ff) << 1;
    if (s) value |= 0xfe000000;
    *to = from + 4 + value;
    *link = (second & 0xd000) == 0xd000;
    return 0;
}

#define CODE_MAX 128

struct code {
    const char *name;
    uint32_t at;
    size_t length;                      /* past CODE_MAX: could not be encoded */
    uint8_t bytes[CODE_MAX];
};

enum { EQ = 0, NE = 1, CS = 2, CC = 3 };
enum { LR = 14 };
#define R(n) (1u << (n))

static struct code *edit(struct code *edits, size_t *n, const char *name, uint32_t at)
{
    struct code *c = &edits[(*n)++];
    c->name = name;
    c->at = at;
    c->length = 0;
    return c;
}

static int apply_edits(const struct image *im, const struct code *edits, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const struct code *e = &edits[i];
        need(e->length <= CODE_MAX, "cannot encode the %s change", e->name);
        need(e->at <= im->size && e->length <= im->size - e->at,
             "internal error: the %s change lies outside the image", e->name);
        for (size_t j = 0; j < i; j++)
            need(e->at + e->length <= edits[j].at || edits[j].at + edits[j].length <= e->at,
                 "%s change overlaps %s change", e->name, edits[j].name);
    }
    for (size_t i = 0; i < n; i++)
        memcpy(im->data + edits[i].at, edits[i].bytes, edits[i].length);
    return 0;
}

static uint32_t here(const struct code *c) { return c->at + (uint32_t)c->length; }

static void op16(struct code *c, uint32_t h)
{
    if (c->length + 2 <= CODE_MAX) wr16(c->bytes + c->length, (uint16_t)h);
    c->length += 2;
}

static void op32(struct code *c, uint32_t first, uint32_t second) { op16(c, first); op16(c, second); }

static void branch(struct code *c, uint32_t to, int link)
{
    uint8_t insn[4] = { 0 };
    if (thumb_branch(insn, here(c), to, link)) c->length = CODE_MAX + 1;
    op32(c, rd16(insn), rd16(insn + 2));
}

static void bl(struct code *c, uint32_t to) { branch(c, to, 1); }
static void b_w(struct code *c, uint32_t to) { branch(c, to, 0); }
static void b16(struct code *c, uint32_t to) { op16(c, 0xe000 | ((to - here(c) - 4) >> 1 & 0x7ff)); }
static void bcond(struct code *c, unsigned cond, uint32_t to)
{
    op16(c, 0xd000 | cond << 8 | ((to - here(c) - 4) >> 1 & 0xff));
}
static void cbz(struct code *c, unsigned rn, uint32_t to)
{
    uint32_t delta = to - here(c) - 4;
    op16(c, 0xb100 | (delta >> 6 & 1) << 9 | (delta >> 1 & 0x1f) << 3 | rn);
}
static void ldr_w(struct code *c, unsigned rt, unsigned rn, unsigned imm) { op32(c, 0xf8d0 | rn, rt << 12 | imm); }
static void ldr(struct code *c, unsigned rt, unsigned rn, unsigned imm) { op16(c, 0x6800 | imm / 4 << 6 | rn << 3 | rt); }
static void mov(struct code *c, unsigned rd, unsigned rm) { op16(c, 0x4600 | (rd >> 3) << 7 | rm << 3 | (rd & 7)); }
static void movs(struct code *c, unsigned rd, unsigned imm) { op16(c, 0x2000 | rd << 8 | imm); }
static void cmp(struct code *c, unsigned rn, unsigned imm) { op16(c, 0x2800 | rn << 8 | imm); }
static void tst_w(struct code *c, unsigned rn, unsigned imm) { op32(c, 0xf010 | rn, 0x0f00 | imm); }
static void add_w_lsl(struct code *c, unsigned rd, unsigned rn, unsigned rm, unsigned shift)
{
    op32(c, 0xeb00 | rn, (shift >> 2) << 12 | rd << 8 | (shift & 3) << 6 | rm);
}
static void add_sp(struct code *c, unsigned rd, unsigned imm) { op16(c, 0xa800 | rd << 8 | imm / 4); }
static void push(struct code *c, unsigned low_regs) { op16(c, 0xb500 | low_regs); }
static void pop(struct code *c, unsigned low_regs) { op16(c, 0xbd00 | low_regs); }
static void bx(struct code *c, unsigned rm) { op16(c, 0x4700 | rm << 3); }
static void blx(struct code *c, unsigned rm) { op16(c, 0x4780 | rm << 3); }
static void nop(struct code *c) { op16(c, 0xbf00); }

/* Comments give the 9B206 instructions each pattern matches. */

/* cmp Rn,#2; it ne; cmpne Rn,#4; bne <fail> */
static const char FMI[] = "b280/ffc0 2802/f8ff bf18 2804/f8ff d100/ff00 2100 4608";
/* ldr Rmaj,[r0,#8]; movs Rres,#1; cbz Rmaj,<ok>; movs Rres,#0; ... bl <printf> */
static const char PTAB_MAJOR[] =
    "6880/ffc0 2001/f8ff b100/fd00 2000/f8ff 4800/ff00 f240/fbf0 0100/8f00 2300 f000/f800 d000/d000";
/* map index prologue ending cmp.w ip,#0; beq <direct> */
static const char MAP_INDEX_FN[] =
    "b5f0 af03 f84d 8d04 b082 f8d7 c008 461c 4615 460e 4680 f1bc 0f00 d000/ff00";
/* ldr.w Rt,[Rctx,#banks]; ... mla Rt,Rt,Rblock,Rx */
static const char MAP_INDEX_SITE[] =
    "eb00/fff0 0080/70f0 f8d0/fff0 .... f8d0/fff0 .... 4400/ff00 fb00/fff0 0000/00f0";
/* lock; ldr r5,[r4,#banks]; unlock; mov r0,r5 (%04x: the bank-count ldr) */
#define BANK_COUNT_FN \
    "b5b0 af02 4604 6c60/f83f f8d4 1000/f000 4788 6c60/f83f %04x f8d4 1000/f000 4788 4628 bdb0"
/* init tail: str.w r0,[r4,#0xbc]; ... b <loop test> */
static const char INIT_TAIL[] =
    "2000 f104/fbff 0600/8f00 f8c4 0000/f000 f104/fbff 0800/8f00 f04f/fbff 0a00/8f00 4683 e000/f800";
/* ldr Rw,[Rctx,#banks]; ldr.w Rp,[Rp,Ridx,lsl #2]; muls Rp,Rw */
static const char MAP_COUNT_SITE[] =
    "f1b0/fff0 0f00/ff00 d200/ff00 f8d0/fff0 .... 6800/f800 f850/fff0 0020/0ff0 4340/ffc0";
/* PTAB flag getter: ldr.w r0,[r0,#flags]; ubfx r0,r0,#8,#1 */
static const char FLAG_GETTER[] =
    "b580 460a 466f 2900/ff00 d200/ff00 f8d0 0000/f000 eb00 0002/8f3f f8d0 0000/f000 f3c0 2000 bd80";
/* mapNandCE: ldr.w Rt,[Rctx,#banks]; ... cmp Rt,r2; bls <panic> */
static const char MAP_CE_FN[] =
    "b5f0 af03 f84d 8d04 b082 f8d0/fff0 .... 461c 4615 460e 4500/ff00 d900/ff00";
/* mapNandBlock: ldr.w r0,[r0,#depth]; cmp r0,r6; bls; ... cbz r0,<direct> */
static const char MAP_BLOCK_FN[] =
    "b5f0 af03 f84d 8d04 b082 4614 460d 2900/ff00 d200/ff00 4680 461e f8d8 0000/f000 eb00 0005/8f3f "
    "f8d0 0000/f000 42b0 d900/ff00 68b8 b100/fd07";

/* Matched only where another instruction points. */
/* ldr.w r5,[r5,#width]; adds r0,r5,r6 */
static const char MAP_BLOCK_DIRECT[] =
    "2d00/ff00 d200/ff00 f8d8 0000/f000 eb00 0505/8f3f f8d5 5000/f000 19a8";
/* ldr r0,=fmt; mov r2,r5; ldr r1,=fn; mov r3,r6; bl <panic> */
static const char MAP_CE_PANIC[] = "4800/ff00 462a 4900/ff00 4633 f000/f800 d000/d000";
/* movw Rm,#0x646e; movt Rm,#0x4772 */
static const char PTAB_MAGIC[] = "f246 406e/70ff f2c4 7072/70ff";
/* ldr r0,=fmt; ldr r1,=fn; bl <panic> */
static const char FLAG_GETTER_PANIC[] = "4800/ff00 4900/ff00 f000/f800 d000/d000";

/* The FMI and PTAB sites as this patch leaves them. */
static const char FMI_PATCHED[] = "b280/ffc0 2802/f8ff bf18 2801/f8ff d100/ff00 2100 4608";
static const char PTAB_MAJOR_PATCHED[] = "6880/ffc0 2001/f8ff 2802/f8ff d300/ff00 2000/f8ff e000/f800";

static int bl_target(const struct image *im, size_t off, size_t *to)
{
    uint32_t target;
    int link;
    need(thumb_branch_target(im->data + off, (uint32_t)off, &target, &link) == 0 && link,
         "no BL at the bound failure path");
    *to = target;
    return 0;
}

struct layout {
    size_t cave, cave_end;
    size_t fmi_cmpne;
    unsigned fmi_reg;
    size_t ptab_cbz, ptab_ok;
    unsigned major_reg, result_reg;
    size_t index_site;
    unsigned index_ctx, index_part, index_saved;
    size_t getter;
    size_t count_site;
    unsigned count_ctx, count_part, count_ptab_reg;
    size_t ce_site;
    unsigned ce_result;
    size_t index_fn, init;
    unsigned banks, lock_cookie, lock_fn, unlock_fn, ptab;
    unsigned max_parts, entry_width, entry_flags;
    uint32_t depth_index;
};

/* The zero gap after the start-up code's terminal `b .`, up to the banner. */
static int locate_cave(const struct image *im, struct layout *l)
{
    static const char *const banners[] = { "iBoot for ", "iBEC for " };
    size_t limit = im->size < 0x400 ? im->size : 0x400, found = 0;
    need((rd32(im->data) & 0xff000000) == 0xea000000, "image does not start with an ARM branch");
    uint32_t imm = rd32(im->data) & 0xffffff;
    size_t loop = 8 + 4 * (size_t)imm - (imm & 0x800000 ? 0x4000000u : 0u);
    while (loop < 0x200 && loop + 4 <= im->size && rd32(im->data + loop) != 0xeafffffe)
        loop += 4;
    need(loop < 0x200 && loop + 4 <= im->size, "no `b .` at the end of the start-up code");
    l->cave = loop + 4;
    for (size_t i = 0; i < 2; i++) {
        size_t length = strlen(banners[i]);
        for (size_t off = l->cave; off + length <= limit; off++)
            if (!memcmp(im->data + off, banners[i], length)) { l->cave_end = off; found++; break; }
    }
    need(found == 1, "no single iBoot or iBEC banner after the start-up code");
    for (size_t off = l->cave; off < l->cave_end; off++)
        need(!im->data[off], "cave %#zx..%#zx is not empty", l->cave, l->cave_end);
    return 0;
}

static int find_checks(const struct image *im, struct layout *l)
{
    size_t fmi, ptab;
    int magic = 0;
    if (find_once(im, "FMI chip-enable count check", FMI, &fmi)) return -1;
    l->fmi_reg = hw(im, fmi) & 7;
    need((hw(im, fmi + 2) >> 8 & 7) == l->fmi_reg && (hw(im, fmi + 6) >> 8 & 7) == l->fmi_reg,
         "FMI check compares a different register than it extracts");
    l->fmi_cmpne = fmi + 6;

    if (find_once(im, "partition table version check", PTAB_MAJOR, &ptab)) return -1;
    l->major_reg = hw(im, ptab) & 7;
    l->result_reg = hw(im, ptab + 2) >> 8 & 7;
    need((hw(im, ptab + 4) & 7) == l->major_reg, "PTAB major cbz tests another register");
    need((hw(im, ptab + 6) >> 8 & 7) == l->result_reg, "PTAB major result register differs");
    need((hw(im, ptab) >> 6 & 0x1f) == 2, "PTAB major is not read from header +8");
    l->ptab_cbz = ptab + 4;
    l->ptab_ok = cbz_target(im, l->ptab_cbz);
    need(l->ptab_ok == ptab + 20, "PTAB major cbz does not skip exactly the error print");
    need(l->ptab_ok + 2 <= im->size && hw(im, l->ptab_ok) == (0x4600 | l->result_reg << 3),
         "PTAB major ok path does not return the result register");
    struct pattern p;
    if (compile_pattern(PTAB_MAGIC, &p)) return -1;
    for (size_t off = ptab >= 0x30 ? ptab - 0x30 : 0; off < ptab && !magic; off += 2)
        magic = pattern_at(im, off, &p);
    need(magic, "PTAB major check is not preceded by the 'Grdn' magic test");
    return 0;
}

static int find_mapping(const struct image *im, struct layout *l)
{
    size_t fn, site, getter, init, count;
    char text[160];

    if (find_once(im, "map index function", MAP_INDEX_FN, &fn) ||
        find_once(im, "map index computation", MAP_INDEX_SITE, &site)) return -1;
    need(bcond_target(im, fn + 26) == site, "map index beq target is not the direct mapID computation");
    struct add_lsl slot = decode_add_lsl(im, site);
    struct mem bank = decode_ldr_w(im, site + 4), offsets = decode_ldr_w(im, site + 8);
    uint32_t add16 = hw(im, site + 12), mla1 = hw(im, site + 14), mla2 = hw(im, site + 16);
    unsigned mla_rn = mla1 & 0xf, mla_ra = mla2 >> 12, mla_rd = mla2 >> 8 & 0xf, mla_rm = mla2 & 0xf;
    need(!(hw(im, site + 2) & 0x8000) && slot.shift == 2, "map index offset table is not word indexed");
    need(bank.rn == slot.rn && offsets.rn == slot.rd && offsets.rt == rdn_hi(add16) && offsets.rt == mla_ra,
         "map index operands are not chained as expected");
    need(mla_rd == bank.rt && mla_rn == bank.rt, "map index multiplier is not the loaded bank count");
    need(bank.rt == 0, "map index bank count is not loaded into r0");
    need(slot.rm != 0, "map index partition is in r0");
    need(slot.rd < 4 && (rm_hi(add16) >= 4 || rm_hi(add16) == slot.rd) && (mla_rm >= 4 || mla_rm == slot.rd),
         "map index keeps a live value in a scratch register");
    l->index_site = site + 4;
    l->index_ctx = slot.rn;
    l->index_part = slot.rm;
    l->index_saved = slot.rd;
    l->banks = bank.imm;

    need(l->banks % 4 == 0 && l->banks <= 124, "bank-count offset does not fit a 16-bit ldr");
    snprintf(text, sizeof(text), BANK_COUNT_FN, 0x6800 | l->banks / 4 << 6 | 4 << 3 | 5);
    if (find_once(im, "bank-count getter", text, &getter)) return -1;
    l->getter = getter;
    l->lock_cookie = decode_ldr(im, getter + 6).imm;
    l->lock_fn = decode_ldr_w(im, getter + 8).imm;
    l->unlock_fn = decode_ldr_w(im, getter + 18).imm;
    need(decode_ldr(im, getter + 14).imm == l->lock_cookie, "bank-count getter offsets disagree");

    if (find_once(im, "mapping init loop", INIT_TAIL, &init) ||
        find_once(im, "map count per partition", MAP_COUNT_SITE, &count)) return -1;
    need(init < count && count < b16_target(im, init + 20), "map count is not inside the mapping init loop");
    struct mem ptab = decode_ldr_w(im, count + 6), width = decode_ldr(im, count + 10);
    uint32_t ld1 = hw(im, count + 12), ld2 = hw(im, count + 14), mul = hw(im, count + 16);
    unsigned part = hw(im, count) & 0xf, index_reg = ld2 & 0xf;
    need(ptab.rn == width.rn && width.imm == l->banks, "map count operands disagree");
    need((ld1 & 0xf) == ptab.rt && ld2 >> 12 == ptab.rt, "map count depth load is not off the PTAB register");
    need((mul & 7) == ptab.rt && (mul >> 3 & 7) == width.rt, "map count multiply operands differ");
    need(width.rt == 0, "map count bank count is not loaded into r0");
    need(ptab.rt < 8, "map count PTAB register is not a low register");
    need(ptab.rn >= 4 && part >= 4 && index_reg >= 4 && part != ptab.rn,
         "map count keeps a live value in a scratch register");
    need((hw(im, init + 2) & 0xf) == ptab.rn && (hw(im, init + 6) & 0xf) == ptab.rn &&
         (hw(im, init + 10) & 0xf) == ptab.rn, "mapping init uses another context register");
    need(decode_modified_imm(im, init + 2) == offsets.imm, "map index offset table differs from the init loop's");
    need((hw(im, init + 16) >> 8 & 0xf) == index_reg, "map count index register is not the init loop's");
    need(rdn_hi(hw(im, init + 18)) == part, "map count partition is not the init loop counter");
    l->count_site = count + 6;
    l->count_ctx = ptab.rn;
    l->count_part = part;
    l->count_ptab_reg = ptab.rt;
    l->ptab = ptab.imm;
    l->max_parts = hw(im, count + 2) & 0xff;
    l->depth_index = decode_modified_imm(im, init + 14);
    l->index_fn = fn;
    l->init = init;
    return 0;
}

static int find_entry(const struct image *im, struct layout *l)
{
    size_t flag, ce, block, flag_fail, ce_fail, direct, panic_flag, panic_ce;

    if (find_once(im, "PTAB entry flag getter", FLAG_GETTER, &flag)) return -1;
    flag_fail = bcond_target(im, flag + 8);
    if (expect_at(im, flag_fail, "flag getter bound failure", FLAG_GETTER_PANIC) ||
        bl_target(im, flag_fail + 4, &panic_flag)) return -1;

    if (find_once(im, "mapNandCE", MAP_CE_FN, &ce)) return -1;
    struct mem bound = decode_ldr_w(im, ce + 10);
    uint32_t cmp16 = hw(im, ce + 20);
    need(bound.imm == l->banks && rdn_hi(cmp16) == bound.rt && rm_hi(cmp16) == 2,
         "mapNandCE bound check differs");
    need(bound.rn == 0 && bound.rt >= 4, "mapNandCE context is not in r0 or bound is in a scratch register");
    ce_fail = bcond_target(im, ce + 22);
    if (expect_at(im, ce_fail, "mapNandCE bound failure", MAP_CE_PANIC) ||
        bl_target(im, ce_fail + 8, &panic_ce)) return -1;
    need(panic_ce == panic_flag, "the two bound failures call different panic routines");
    l->ce_site = ce + 10;
    l->ce_result = bound.rt;

    if (find_once(im, "mapNandBlock", MAP_BLOCK_FN, &block)) return -1;
    direct = cbz_target(im, block + 40);
    if (expect_at(im, direct, "mapNandBlock direct path", MAP_BLOCK_DIRECT)) return -1;

    need((hw(im, flag + 6) & 0xff) == l->max_parts && (hw(im, block + 14) & 0xff) == l->max_parts &&
         (hw(im, direct) & 0xff) == l->max_parts, "partition limits disagree");
    need(decode_ldr_w(im, flag + 10).imm == l->ptab && decode_ldr_w(im, block + 22).imm == l->ptab &&
         decode_ldr_w(im, direct + 4).imm == l->ptab, "PTAB pointer offsets disagree");
    need(decode_add_lsl(im, flag + 14).shift == 4 && decode_add_lsl(im, block + 26).shift == 4 &&
         decode_add_lsl(im, direct + 8).shift == 4, "PTAB entry stride is not 16");
    unsigned depth = decode_ldr_w(im, block + 30).imm;
    l->entry_width = decode_ldr_w(im, direct + 12).imm;
    l->entry_flags = decode_ldr_w(im, flag + 18).imm;
    need(depth % 4 == 0 && l->depth_index == depth / 4, "init loop depth index disagrees with mapNandBlock");
    need(l->entry_width + 4 == depth && l->entry_flags == depth + 4,
         "PTAB entry layout is not {tag, width, depth, flags}");
    need(l->index_fn < l->getter && l->getter < l->init && l->init < l->count_site &&
         l->count_site < l->ptab_cbz && l->ptab_cbz < flag && flag < ce && ce < block &&
         block - l->index_fn < 0x2000,
         "NAND partition routines are not laid out as one module");
    return 0;
}

enum { STUB_MAP_INDEX, STUB_MAP_COUNT, STUB_MAP_CE, STUB_BANK_COUNT, STUBS };

static void emit_cave(struct code *c, const struct layout *l, uint32_t sym[STUBS])
{
    uint32_t pool_width = here(c), global_banks = pool_width + 0x24;

    /* pool_width(r0=ctx, r1=part): a pool partition's width, else the global count */
    ldr_w(c, 2, 0, l->ptab);
    cbz(c, 2, global_banks);
    cmp(c, 1, l->max_parts);
    bcond(c, CS, global_banks);
    add_w_lsl(c, 2, 2, 1, 4);
    ldr_w(c, 3, 2, l->entry_flags);
    tst_w(c, 3, FLAG_SLICE);
    bcond(c, NE, global_banks);
    tst_w(c, 3, FLAG_POOL);
    bcond(c, EQ, global_banks);
    ldr_w(c, 0, 2, l->entry_width);
    bx(c, LR);
    ldr(c, 0, 0, l->banks);
    bx(c, LR);

    sym[STUB_MAP_INDEX] = here(c);
    push(c, R(l->index_saved));
    mov(c, 0, l->index_ctx);
    mov(c, 1, l->index_part);
    bl(c, pool_width);
    pop(c, R(l->index_saved));

    sym[STUB_MAP_COUNT] = here(c);
    push(c, R(7));
    mov(c, 0, l->count_ctx);
    mov(c, 1, l->count_part);
    bl(c, pool_width);
    ldr_w(c, l->count_ptab_reg, l->count_ctx, l->ptab);
    pop(c, R(7));

    sym[STUB_MAP_CE] = here(c);
    push(c, R(0) | R(1) | R(2) | R(3));
    bl(c, pool_width);
    mov(c, l->ce_result, 0);
    pop(c, R(0) | R(1) | R(2) | R(3));

    sym[STUB_BANK_COUNT] = here(c);
    push(c, R(4) | R(5) | R(7));
    add_sp(c, 7, 8);
    mov(c, 4, 0);
    mov(c, 5, 1);
    ldr(c, 0, 4, l->lock_cookie);
    ldr_w(c, 1, 4, l->lock_fn);
    blx(c, 1);
    mov(c, 0, 4);
    mov(c, 1, 5);
    bl(c, pool_width);
    mov(c, 5, 0);
    ldr(c, 0, 4, l->lock_cookie);
    ldr_w(c, 1, 4, l->unlock_fn);
    blx(c, 1);
    mov(c, 0, 5);
    pop(c, R(4) | R(5) | R(7));
}

static int ppn_patch(uint8_t *image, size_t size)
{
    const struct image view = { image, size }, *im = &view;
    struct layout l;
    struct code edits[7], *c;
    struct pattern marker;
    uint32_t sym[STUBS];
    size_t n = 0;

    memset(&l, 0, sizeof(l));
    need(size >= 0x400 && size <= MAX_IMAGE, "size %zu is not that of an iBoot", size);
    need((rd32(image + 0x20) - 0x40) % 0x100000 == 0, "reset vector literal is not image base + 0x40");
    if (compile_pattern(FMI_PATCHED, &marker)) return -1;
    need(find_pattern(im, 0, size, &marker, NULL, 0) == 0, "FMI check already patched");
    if (compile_pattern(PTAB_MAJOR_PATCHED, &marker)) return -1;
    need(find_pattern(im, 0, size, &marker, NULL, 0) == 0, "PTAB version check already patched");
    if (locate_cave(im, &l) || find_checks(im, &l) || find_mapping(im, &l) || find_entry(im, &l))
        return -1;

    c = edit(edits, &n, "cave", (uint32_t)l.cave);
    emit_cave(c, &l, sym);
    need(c->length <= l.cave_end - l.cave, "helper (%zu bytes) does not fit the cave (%zu bytes)",
         c->length, l.cave_end - l.cave);

    cmp(edit(edits, &n, "FMI check", (uint32_t)l.fmi_cmpne), l.fmi_reg, 1);

    c = edit(edits, &n, "PTAB version check", (uint32_t)l.ptab_cbz);
    cmp(c, l.major_reg, 2);
    bcond(c, CC, (uint32_t)l.ptab_ok);
    movs(c, l.result_reg, 0);
    b16(c, (uint32_t)l.ptab_ok);

    bl(edit(edits, &n, "map index", (uint32_t)l.index_site), sym[STUB_MAP_INDEX]);
    b_w(edit(edits, &n, "bank-count getter", (uint32_t)l.getter), sym[STUB_BANK_COUNT]);
    c = edit(edits, &n, "map count", (uint32_t)l.count_site);
    bl(c, sym[STUB_MAP_COUNT]);
    nop(c);
    bl(edit(edits, &n, "mapNandCE", (uint32_t)l.ce_site), sym[STUB_MAP_CE]);

    if (apply_edits(im, edits, n)) return -1;
    printf("ib32_patch_ppn_pools: FMI count check at %#zx, PTAB version check at %#zx, "
           "%zu-byte helper at %#zx, 4 bank-count sites hooked\n",
           l.fmi_cmpne, l.ptab_cbz, edits[0].length, l.cave);
    return 0;
}

int ib32_patch_ppn_pools(struct iboot_img *iboot_in) {
    printf("%s: Entering...\n", __FUNCTION__);
    return ppn_patch(iboot_in->buf, iboot_in->len) == 0;
}
