/*
 * nandchips.c - add later NAND chips to the H2FMI tables of iPhone 4, iPod touch 4 iOS 3.x/4.x and
 *               iPad 2 (iPad2,1-2,3) iOS 4.3.x/5.0.x iBoot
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
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "include/patchers.h"

#define CHIP_STRIDE 0x1c
#define T2_STRIDE 0x18
#define T3_STRIDE 0x1c
#define POOL_WINDOW 0x100
#define MAX_OFFS (2 * POOL_WINDOW / 4 + 1)

/* iPhone 4 donor entries from the iOS 7.1.2 iBEC: chip geometry, config, timing. */
static const char *const a4_chip[] = {
    "ecd7947a000000003810800000208002100000000800000001000000",
    "ecded57a000000007020800000208002100000000800000002000000",
    "ecd7947200000000381080000020b4010c0000000800000001000000",
    "ecded57200000000702080000020b4010c0000000800000002000000",
    "ecd7d52900000000002080000010da00080000000200000002000000",
    "add7942500000000002080000010e0000c0000000300000001000000",
    "98e7943200000000041080000020c001100000000100000001000000",
    "98d79432000000003410800000207801080000000100000001000000",
    "98de9532000000006820800000207801080000000100000002000000",
    "98ee953200000000082080000020c001180000000100000002000000",
    "2c68044600000000001000010010e0000c0000000700000001000000",
    "2c8805c600000000002000010010e000e00000000700000002000000",
    "2ca805cb00000000002000010020c001180000000700000002000000",
    "2c88044b00000000001000010020c001180000000700000001000000",
    "45de9532000000000020800000207801080000000900000002000000",
    "4548943200000000001080000020c001080000000900000001000000",
    "4568953200000000002080000020c001080000000900000002000000",
    "452d9482000000000010000100208002080000000900000001000000",
    "454d9482000000000010000100208002080000000900000001000000",
    "45299432000000000010800000208002100000000900000001000000",
};
static const char *const a4_config[] = {
    "02012c680446000000000400000000000000000014001200",
    "02012c8805c6000000000400000000000000000014001200",
    "02012ca805cb000000000400000000000000000014001200",
    "020198de9532000000000400000000000000000011001500",
    "020198d79432000000000400000000000000000011001500",
    "020198e79432000000000400000000000000000011001500",
    "020198ee9532000000000400000000000000000011001500",
    "020198ee9532000000000800000000000000000011001500",
    "0201add79425000000000200000000000000000014001000",
    "0201add79425000000000400000000000000000014001000",
    "0201ecd7d529000000000400000000000000000014001000",
    "0201ecd7947a000000000200000000000000000014001000",
    "0201ecd79472000000000400000000000000000014001000",
    "0201ecd79472000000000200000000000000000014001000",
    "0201ecded572000000000400000000000000000014001000",
    "0201ecded572000000000800000000000000000014001000",
    "0201ecd7947a000000000400000000000000000014001000",
    "0201ecded57a000000000400000000000000000014001000",
    "020145489432000000000400000000000000000011001500",
    "020145689532000000000400000000000000000011001500",
    "020145de9532000000000400000000000000000011001500",
    "020145299432000000000200000000000000000011001500",
    "02012c88044b000000000200000000000000000014001200",
    "02012c88044b000000000400000000000000000014001200",
    "0201452d9482000000000200000000000000000011001500",
    "0201454d9482000000000400000000000000000011001500",
};
static const char *const a4_timing[] = {
    "0201ecd7947a0000000002000000000000000000190c0a190c0a140f",
    "0201ecd7947a0000000004000000000000000000190c0a190c0a140f",
    "0201ecded57a0000000004000000000000000000190c0a190c0a140f",
    "0201ecd7947200000000020000000000000000001e0f0a1e0f0a190f",
    "0201ecd7947200000000040000000000000000001e0f0a1e0f0a190f",
    "0201ecded57200000000040000000000000000001e0f0a1e0f0a140f",
    "0201ecded57200000000080000000000000000001e0f0a1e0f0a190f",
    "0201ecd7d52900000000040000000000000000001e0f0a1e0f0a140f",
    "0201add794250000000004000000000000000000190c0a190c0a140f",
    "0201add794250000000004000000000000000000190c0a190c0a140f",
    "0201add794250000000002000000000000000000190c0a190c0a140f",
    "020198d794320000000004000000000000000000190c0a190c0a1419",
    "020198de95320000000004000000000000000000190c0a190c0a1419",
    "020198e794320000000004000000000000000000190c0a190c0a1419",
    "020198ee95320000000004000000000000000000190c0a190c0a1419",
    "020198ee95320000000008000000000000000000190c0a190c0a1419",
    "02012c6804460000000004000000000000000000190c0a190c0a140f",
    "02012c8805c60000000004000000000000000000140a07140a07100f",
    "02012ca805cb0000000004000000000000000000140a07140a07100f",
    "02012c88044b0000000002000000000000000000140a07140a07100f",
    "02012c88044b0000000004000000000000000000140a07140a07100f",
    "020145de95320000000004000000000000000000190c0a190c0a141e",
    "0201454894320000000004000000000000000000190c0a190c0a1419",
    "0201456895320000000004000000000000000000190c0a190c0a1419",
    "0201452d94820000000002000000000000000000190c0a190c0a1419",
    "0201454d94820000000004000000000000000000190c0a190c0a1419",
    "0201452994320000000002000000000000000000140c0a140c0a1419",
};

/* iPod touch 4 donor entries from the iOS 6.1.6 iBoot. */
static const char *const n81_chip[] = {
    "ecd7947a000000003810800000208002100000000800000001000000",
    "ecded57a000000007020800000208002100000000800000002000000",
    "ecd7947200000000381080000020b4010c0000000800000001000000",
    "ecded57200000000702080000020b4010c0000000800000002000000",
    "add7949a00000000000800010020c001180000000800000001000000",
    "adde959a00000000001000010020c001180000000800000002000000",
    "98e7943200000000041080000020c001100000000100000001000000",
    "98ee953200000000082080000020c001180000000100000002000000",
    "2ca805cb00000000002000010020c001180000000700000002000000",
    "2c88044b00000000001000010020c001180000000700000001000000",
    "4568953200000000002080000020c001080000000900000002000000",
    "454d9482000000000010000100208002080000000900000001000000",
    "456d9582000000000020000100208002100000000900000002000000",
    "45299432000000000010800000208002100000000900000001000000",
};
static const char *const n81_config[] = {
    "0201ecd7947a000000000200000000000000000014001000",
    "0201ecded57a000000000400000000000000000014001000",
    "0201ecd79472000000000200000000000000000014001000",
    "0201ecd79472000000000400000000000000000014001000",
    "0201ecded572000000000400000000000000000014001000",
    "0202ecded5720000000004ecded572000000000414001000",
    "0201ecded572000000000800000000000000000014001000",
    "0202ecded5720000000008ecded572000000000814001000",
    "0201add7949a000000000200000000000000000014001000",
    "0201adde959a000000000400000000000000000014001000",
    "020198ee9532000000000400000000000000000011001500",
    "020198e79432000000000400000000000000000011001500",
    "020198e79432000000000200000000000000000011001500",
    "020198ee9532000000000800000000000000000011001500",
    "020145689532000000000400000000000000000011001500",
    "0201454d9482000000000400000000000000000011001500",
    "0201456d9582000000000400000000000000000011001500",
    "020145299432000000000200000000000000000011001500",
    "02012ca805cb000000000400000000000000000014001200",
    "02012c88044b000000000400000000000000000014001200",
};
static const char *const n81_timing[] = {
    "0201ecd7947a0000000002000000000000000000190c0a190c0a140f",
    "0201ecded57a0000000004000000000000000000190c0a190c0a140f",
    "0201ecd7947200000000020000000000000000001e0f0a1e0f0a190f",
    "0201ecd7947200000000040000000000000000001e0f0a1e0f0a190f",
    "0201ecded57200000000040000000000000000001e0f0a1e0f0a140f",
    "0202ecded5720000000004ecded57200000000041e0f0a1e0f0a140f",
    "0201ecded57200000000080000000000000000001e0f0a1e0f0a190f",
    "0202ecded5720000000008ecded57200000000081e0f0a1e0f0a190f",
    "0201add7949a0000000002000000000000000000190c0a190c0a140f",
    "0201adde959a0000000004000000000000000000190c0a190c0a140f",
    "020198e794320000000004000000000000000000190c0a190c0a1419",
    "020198ee95320000000004000000000000000000190c0a190c0a1419",
    "020198ee95320000000008000000000000000000190c0a190c0a1419",
    "020198e794320000000002000000000000000000190c0a190c0a1419",
    "02012ca805cb0000000004000000000000000000140a07140a07100f",
    "02012c88044b0000000004000000000000000000140a07140a07100f",
    "0201456895320000000004000000000000000000190c0a190c0a1419",
    "0201454d94820000000004000000000000000000190c0a190c0a1419",
    "0201456d95820000000004000000000000000000190c0a190c0a1419",
    "0201452994320000000002000000000000000000140c0a140c0a1419",
};

/* iPad 2 (iPad2,1-2,3) donor entries from the iOS 5.1.1 iBoot/iBEC. */
static const char *const a5_chip[] = {
    "ecd7947a000000003810800000208002100000000800000001000000",
    "ecded57a000000007020800000208002100000000800000002000000",
    "ecd7947200000000381080000020b4010c0000000800000001000000",
    "ecded57200000000702080000020b4010c0000000800000002000000",
    "98e7943200000000041080000020c001100000000100000001000000",
    "98ee953200000000082080000020c001180000000100000002000000",
    "2c88044b00000000001000010020c001180000000700000001000000",
    "4548943200000000001080000020c001080000000900000001000000",
    "4568953200000000002080000020c001080000000900000002000000",
    "452d9482000000000010000100208002100000000900000001000000",
    "454d9482000000000010000100208002100000000900000001000000",
    "45299432000000000010800000208002100000000900000001000000",
};
static const char *const a5_config[] = {
    "0201ecd7947a000000000400000000000000000014001000",
    "0202ecd7947a0000000004ecd7947a000000000414001000",
    "0202ecded57a0000000004ecded57a000000000414001000",
    "0202ecd794720000000004ecd79472000000000414001000",
    "0201ecd79472000000000400000000000000000014001000",
    "0201ecded572000000000400000000000000000014001000",
    "0202ecded5720000000004ecded572000000000414001000",
    "0202ecded5720000000008ecded572000000000801000100",
    "0201ecded572000000000800000000000000000014001000",
    "020298ee9532000000000898ee9532000000000801000100",
    "020198e79432000000000400000000000000000011001500",
    "020298e79432000000000498e79432000000000411001500",
    "020198ee9532000000000400000000000000000011001500",
    "020298ee9532000000000498ee9532000000000411001500",
    "02012c88044b000000000200000000000000000014001200",
    "02022c88044b00000000022c88044b000000000214001200",
    "02022c88044b00000000042c88044b000000000414001200",
    "0202454d94820000000004454d9482000000000411001500",
    "020145299432000000000200000000000000000011001500",
    "0201452d9482000000000200000000000000000011001500",
    "020145489432000000000400000000000000000011001500",
    "0202452d94820000000002452d9482000000000211001500",
    "020245489432000000000445489432000000000411001500",
    "020145689532000000000400000000000000000011001500",
    "020245689532000000000445689532000000000411001500",
};
static const char *const a5_timing[] = {
    "0201ecd7947a0000000004000000000000000000190c0a190c0a140f",
    "0202ecd7947a0000000004ecd7947a0000000004190c0a190c0a140f",
    "0202ecded57a0000000004ecded57a0000000004190c0a190c0a140f",
    "0201ecd7947200000000040000000000000000001e0f0a1e0f0a190f",
    "0202ecd794720000000004ecd7947200000000041e0f0a1e0f0a190f",
    "0201ecded57200000000040000000000000000001e0f0a1e0f0a190f",
    "0202ecded5720000000004ecded57200000000041e0f0a1e0f0a190f",
    "0201ecded57200000000080000000000000000001e0f0a1e0f0a190f",
    "0202ecded5720000000008ecded57200000000081e0f0a1e0f0a190f",
    "020198e794320000000004000000000000000000190c0a190c0a1419",
    "020298e79432000000000498e794320000000004190c0a190c0a1419",
    "020198ee95320000000004000000000000000000190c0a190c0a1419",
    "020298ee9532000000000498ee95320000000004190c0a190c0a1419",
    "020298ee9532000000000898ee95320000000008190c0a190c0a1419",
    "02012c88044b0000000002000000000000000000140a07140a07100f",
    "02022c88044b00000000022c88044b0000000002140a07140a07100f",
    "02022c88044b00000000042c88044b0000000004140a07140a07100f",
    "0202452d94820000000002452d94820000000002190c0a190c0a1419",
    "0201454894320000000004000000000000000000190c0a190c0a1419",
    "0201456895320000000004000000000000000000190c0a190c0a1419",
    "0202454d94820000000004454d94820000000004190c0a190c0a1419",
    "0201452994320000000002000000000000000000140c0a140c0a1419",
    "0202454894320000000004454894320000000004190c0a190c0a1419",
    "0202456895320000000004456895320000000004190c0a190c0a1419",
    "0201452d94820000000002000000000000000000190c0a190c0a1419",
};

#define NELEM(a) (sizeof(a) / sizeof(*(a)))
struct nand_soc {
    uint32_t base;
    const char *board;  /* only images naming this board, or any if NULL */
    int a5;         /* struct-based lookup, data padding quirk */
    const char *const *donor[3];
    size_t ndonor[3];
};
static const struct nand_soc nand_socs[] = {
    { 0x5ff00000, "n81ap", 0, { n81_chip, n81_config, n81_timing }, { NELEM(n81_chip), NELEM(n81_config), NELEM(n81_timing) } },
    { 0x84000000, "n81ap", 0, { n81_chip, n81_config, n81_timing }, { NELEM(n81_chip), NELEM(n81_config), NELEM(n81_timing) } },
    { 0x5ff00000, NULL, 0, { a4_chip, a4_config, a4_timing }, { NELEM(a4_chip), NELEM(a4_config), NELEM(a4_timing) } },
    { 0x84000000, NULL, 0, { a4_chip, a4_config, a4_timing }, { NELEM(a4_chip), NELEM(a4_config), NELEM(a4_timing) } },
    { 0x9ff00000, NULL, 1, { a5_chip, a5_config, a5_timing }, { NELEM(a5_chip), NELEM(a5_config), NELEM(a5_timing) } },
};

struct nand_word { uint32_t value; size_t off; };
struct nand_table { size_t start, end, stride; };

struct nand_ctx {
    const uint8_t *b;
    size_t len;
    uint32_t base;
    struct nand_word *sorted;   /* every aligned word, by value then offset */
    size_t nwords;
    int a5;
};

static uint32_t nand_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t nand_rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static int nand_maker(uint8_t m) { return m == 0x98 || m == 0xec || m == 0xad || m == 0x45 || m == 0x2c; }

static int nand_word_cmp(const void *a, const void *b) {
    const struct nand_word *x = a, *y = b;
    if (x->value != y->value) return x->value < y->value ? -1 : 1;
    return x->off < y->off ? -1 : x->off > y->off;
}

static size_t nand_lower_bound(const struct nand_ctx *c, uint64_t v) {
    size_t lo = 0, hi = c->nwords;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (c->sorted[mid].value < v) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static int nand_any_word_in(const struct nand_ctx *c, uint64_t lo, uint64_t hi) {
    size_t i = nand_lower_bound(c, lo);
    return i < c->nwords && c->sorted[i].value < hi;
}

static int is_chip(const struct nand_ctx *c, size_t o) {
    const uint8_t *b = c->b;
    return o + CHIP_STRIDE <= c->len && nand_maker(b[o]) && !nand_rd32(b + o + 4) &&
        !(o >= 2 && b[o - 2] == 2 && (b[o - 1] == 1 || b[o - 1] == 2));
}

/* 02 01 <id8> <ce> entry, or 02 02 <id8> <ce> <id8> <ce>. */
static int is_tagged(const struct nand_ctx *c, size_t o) {
    const uint8_t *b = c->b;
    if (!(o + 10 <= c->len && b[o] == 2 && nand_maker(b[o + 2]) && !nand_rd32(b + o + 6))) return 0;
    if (b[o + 1] == 1) return 1;
    return b[o + 1] == 2 && o + 0x14 <= c->len && nand_maker(b[o + 11]) && !nand_rd32(b + o + 15);
}

/* Largest end in ends with every entry in [start, end) valid, or 0. */
static size_t table_end(const struct nand_ctx *c, size_t start, size_t stride,
                        int (*check)(const struct nand_ctx *, size_t), const size_t *ends, size_t nends) {
    size_t best = 0;
    for (size_t k = 0; k < nends; k++) {
        size_t end = ends[k], o;
        if (end <= start || (end - start) % stride) continue;
        for (o = start; o < end && check(c, o); o += stride);
        if (o >= end) best = end;
    }
    return best;
}

static int size_cmp(const void *a, const void *b) {
    size_t x = *(const size_t *)a, y = *(const size_t *)b;
    return x < y ? -1 : x > y;
}

static int find_tables(const struct nand_ctx *c, size_t *pool_lo, size_t *pool_hi, struct nand_table t[3]) {
    if (c->len < CHIP_STRIDE) return 0;
    for (size_t cs = 0; cs < c->len - CHIP_STRIDE; cs += 4) {
        size_t first = nand_lower_bound(c, (uint64_t)c->base + cs);
        if (first >= c->nwords || c->sorted[first].value != (uint64_t)c->base + cs || !is_chip(c, cs)) continue;
        for (size_t k = first; k < c->nwords && c->sorted[k].value == c->sorted[first].value; k++) {
            size_t lit = c->sorted[k].off, lo = lit > POOL_WINDOW ? lit - POOL_WINDOW : 0;
            size_t hi = lit + POOL_WINDOW, offs[MAX_OFFS], noffs = 0;
            if (hi > c->len - 4) hi = c->len - 4;
            for (size_t o = lo; o <= hi; o += 4) {
                uint32_t w = nand_rd32(c->b + o);
                if (w >= c->base && w - c->base <= c->len) offs[noffs++] = w - c->base;
            }
            qsort(offs, noffs, sizeof(*offs), size_cmp);
            size_t u = 0;
            for (size_t i = 0; i < noffs; i++)
                if (!u || offs[u - 1] != offs[i]) offs[u++] = offs[i];
            noffs = u;
            size_t ce = table_end(c, cs, CHIP_STRIDE, is_chip, offs, noffs);
            if (!ce || (ce - cs) / CHIP_STRIDE < 8) continue;
            struct nand_table found[2];
            int nfound = 0;
            static const size_t strides[2] = { T2_STRIDE, T3_STRIDE };
            for (int n = 0; n < 2; n++) {
                for (size_t i = 0; i < noffs; i++) {
                    size_t s = offs[i], e;
                    if (!is_tagged(c, s) || (nfound && found[0].start == s)) continue;
                    e = table_end(c, s, strides[n], is_tagged, offs, noffs);
                    if (e && (e - s) / strides[n] >= 4) {
                        found[nfound++] = (struct nand_table){ s, e, strides[n] };
                        break;
                    }
                }
                if (nfound != n + 1) break;
            }
            if (nfound == 2) {
                *pool_lo = lo;
                *pool_hi = hi;
                t[0] = (struct nand_table){ cs, ce, CHIP_STRIDE };
                t[1] = found[0];
                t[2] = found[1];
                return 1;
            }
        }
    }
    return 0;
}

static uint8_t *merged(const struct nand_ctx *c, const struct nand_table *t, const char *const *donor,
                       size_t ndonor, size_t keylen, size_t *length, size_t *added) {
    size_t old = t->end - t->start;
    uint8_t *out = malloc(old + ndonor * t->stride);
    if (!out) return NULL;
    memcpy(out, c->b + t->start, old);
    *length = old;
    *added = 0;
    int two_bus = 0;
    for (size_t o = 0; keylen > 4 && o < old; o += t->stride) two_bus |= out[o + 1] == 2;
    for (size_t d = 0; d < ndonor; d++) {
        uint8_t entry[0x20];
        for (size_t i = 0; i < t->stride; i++) {
            unsigned v;
            sscanf(donor[d] + 2 * i, "%2x", &v);
            entry[i] = (uint8_t)v;
        }
        /* Only iBoots that already use two-bus entries are known to parse them. */
        if (keylen > 4 && entry[1] == 2 && !two_bus) continue;
        size_t o;
        for (o = 0; o < old && memcmp(out + o, entry, keylen); o += t->stride);
        if (o < old) continue;
        memcpy(out + *length, entry, t->stride);
        *length += t->stride;
        ++*added;
    }
    return out;
}

/* 1: end bound (compared after loading), 0: start, -1: unknown. */
static int literal_role(const struct nand_ctx *c, size_t lit) {
    int roles = 0;
    for (size_t pc = lit > 0x1000 ? lit - 0x1000 : 0; pc < lit; pc += 2) {
        uint16_t hw = nand_rd16(c->b + pc);
        unsigned rd;
        size_t p;
        if ((hw & 0xf800) == 0x4800 && ((pc + 4) & ~(size_t)3) + (hw & 0xff) * 4 == lit) {
            rd = (hw >> 8) & 7;
            p = pc + 2;
        } else if (hw == 0xf8df && ((pc + 4) & ~(size_t)3) + (nand_rd16(c->b + pc + 2) & 0xfff) == lit) {
            rd = nand_rd16(c->b + pc + 2) >> 12;
            p = pc + 4;
        } else continue;
        int compared = 0;
        for (int n = 0; n < 4; n++) {
            if (p + 2 > c->len) return -1;
            hw = nand_rd16(c->b + p);
            if ((hw & 0xffc0) == 0x4280 && (rd == (hw & 7u) || rd == ((hw >> 3) & 7u))) compared = 1;
            if ((hw & 0xff00) == 0x4500 && (rd == ((hw & 7u) | ((hw >> 4) & 8u)) || rd == ((hw >> 3) & 0xfu)))
                compared = 1;
            p += (hw >> 11) >= 0x1d ? 4 : 2;
        }
        roles |= compared ? 2 : 1;
    }
    return roles == 2 ? 1 : roles == 1 ? 0 : -1;
}

/* A5 lookups address the tables as struct base + immediate. */
static int thumb32(uint16_t hw) { return (hw >> 11) >= 0x1d; }

static uint32_t thumb_expand_imm(uint32_t imm12) {
    uint32_t v = imm12 & 0xff;
    if (!(imm12 >> 10)) {
        switch ((imm12 >> 8) & 3) {
        case 0: return v;
        case 1: return v << 16 | v;
        case 2: return v << 24 | v << 8;
        default: return v << 24 | v << 16 | v << 8 | v;
        }
    }
    uint32_t r = imm12 >> 7, u = 0x80 | (imm12 & 0x7f);
    return u >> r | u << (32 - r);
}

static size_t pc_literal(const struct nand_ctx *c, size_t pc, unsigned *rt) {
    uint16_t hw = nand_rd16(c->b + pc);
    size_t lit;
    if ((hw & 0xf800) == 0x4800) {
        *rt = (hw >> 8) & 7;
        lit = ((pc + 4) & ~(size_t)3) + (hw & 0xff) * 4;
    } else if (hw == 0xf8df && pc + 4 <= c->len) {
        uint16_t hw2 = nand_rd16(c->b + pc + 2);
        *rt = hw2 >> 12;
        lit = ((pc + 4) & ~(size_t)3) + (hw2 & 0xfff);
    } else return SIZE_MAX;
    return lit + 4 <= c->len ? lit : SIZE_MAX;
}

static int add_imm32(const struct nand_ctx *c, size_t pc, unsigned *rd, unsigned *rn, int64_t *imm) {
    if (pc + 4 > c->len) return 0;
    uint16_t hw = nand_rd16(c->b + pc), hw2 = nand_rd16(c->b + pc + 2);
    uint32_t imm12 = (hw >> 10 & 1) << 11 | (hw2 >> 12 & 7) << 8 | (hw2 & 0xff);
    if (hw2 & 0x8000) return 0;
    switch (hw & 0xfbf0) {
    case 0xf100: *imm = thumb_expand_imm(imm12); break;
    case 0xf1a0: *imm = -(int64_t)thumb_expand_imm(imm12); break;
    case 0xf200: *imm = imm12; break;
    case 0xf2a0: *imm = -(int64_t)imm12; break;
    default: return 0;
    }
    *rn = hw & 0xf;
    *rd = hw2 >> 8 & 0xf;
    return *rn != 15;
}

static int reg_offset(const struct nand_ctx *c, size_t pc, unsigned rn, int64_t *off) {
    uint16_t hw = nand_rd16(c->b + pc);
    unsigned rd, base;
    if (thumb32(hw)) {
        if (pc + 4 > c->len) return 0;
        uint16_t hw2 = nand_rd16(c->b + pc + 2);
        if (add_imm32(c, pc, &rd, &base, off)) return base == rn;
        if ((hw & 0xfe80) == 0xf880) { *off = hw2 & 0xfff; return (hw & 0xfu) == rn; }
        if ((hw & 0xffe0) == 0xe9c0) { *off = (hw2 & 0xff) * 4; return (hw & 0xfu) == rn; }
        return 0;
    }
    static const unsigned scale[6] = { 4, 4, 1, 1, 2, 2 };
    if (hw >> 11 >= 0xc && hw >> 11 <= 0x11) { *off = (hw >> 6 & 0x1f) * scale[(hw >> 11) - 0xc]; return (hw >> 3 & 7u) == rn; }
    if ((hw & 0xfe00) == 0x1c00) { *off = hw >> 6 & 7; return (hw >> 3 & 7u) == rn; }
    if ((hw & 0xf800) == 0x3000) { *off = hw & 0xff; return (hw >> 8 & 7u) == rn; }
    return 0;
}

#define SITE_WINDOW 5
#define ACCESS_WINDOW 8

struct nand_site { size_t ldr, add, cmp; uint32_t value; unsigned rd, rn; int64_t imm; };

static int count_cmp(const struct nand_ctx *c, size_t from, size_t to, size_t stride, size_t *cmp) {
    int found = 0, strided = 0;
    for (size_t pc = from; pc + 4 <= to;) {
        uint16_t hw = nand_rd16(c->b + pc);
        unsigned rd, rn;
        int64_t imm;
        if ((hw & 0xf800) == 0x2800 && (hw & 0xff) >= 2) {
            uint16_t next = nand_rd16(c->b + pc + 2);
            unsigned cond = next >> 8 & 0xf;
            if ((next & 0xf000) == 0xd000 && (cond == 2 || cond == 3)) { *cmp = pc; found++; }
        }
        if (add_imm32(c, pc, &rd, &rn, &imm) && imm == (int64_t)stride) strided = 1;
        pc += thumb32(hw) ? 4 : 2;
    }
    return found == 1 && strided;
}

/* iOS 5.0.x A5: one struct base literal, add.w table offsets, cmp #count loop bounds. */
static int find_struct_tables(const struct nand_ctx *c, struct nand_table t[3], struct nand_site site[3]) {
    struct nand_site chip = {0}, tagged[2];
    int nchip = 0, ntagged = 0;
    for (size_t pc = 0; pc + 4 <= c->len; pc += 2) {
        unsigned rt;
        size_t lit = pc_literal(c, pc, &rt);
        if (lit == SIZE_MAX) continue;
        uint32_t v = nand_rd32(c->b + lit);
        if (v < c->base || v - c->base >= c->len) continue;
        size_t q = pc + (thumb32(nand_rd16(c->b + pc)) ? 4 : 2);
        for (int n = 0; n < SITE_WINDOW && q + 4 <= c->len; n++) {
            unsigned rd, rn;
            int64_t imm;
            uint16_t hw = nand_rd16(c->b + q);
            if (add_imm32(c, q, &rd, &rn, &imm) && rn == rt && rd < 13) {
                int64_t tgt = (int64_t)v - c->base + imm;
                if (tgt >= CHIP_STRIDE && tgt + 8 * CHIP_STRIDE <= (int64_t)c->len) {
                    struct nand_site s = { pc, q, 0, v, rd, rn, imm };
                    size_t o = (size_t)tgt, k;
                    for (k = 0; k < 8 && is_chip(c, o + k * CHIP_STRIDE); k++);
                    if (k == 8 && !is_chip(c, o - CHIP_STRIDE)) {
                        if (nchip++ == 0) chip = s;
                    } else if (is_tagged(c, o)) {
                        if (ntagged < 2) tagged[ntagged] = s;
                        ntagged++;
                    }
                }
            }
            q += thumb32(hw) ? 4 : 2;
        }
    }
    if (nchip != 1 || ntagged != 2) {
        if (nchip || ntagged)
            printf("%s: Expected 1 chip and 2 config/timing table sites, found %d and %d\n", __FUNCTION__, nchip, ntagged);
        return 0;
    }
    if (tagged[0].ldr > tagged[1].ldr) { struct nand_site tmp = tagged[0]; tagged[0] = tagged[1]; tagged[1] = tmp; }
    site[0] = chip; site[1] = tagged[0]; site[2] = tagged[1];
    if (site[1].value != site[0].value || site[2].value != site[0].value ||
        !(site[0].ldr < site[1].ldr && site[1].ldr < site[2].ldr && site[2].ldr - site[0].ldr < 0x400)) {
        printf("%s: The table sites do not share one struct base\n", __FUNCTION__);
        return 0;
    }
    static const size_t strides[3] = { CHIP_STRIDE, T2_STRIDE, T3_STRIDE };
    for (int i = 0; i < 3; i++) {
        size_t to = i < 2 ? site[i + 1].ldr : site[i].add + 4 + 0x40;
        if (to > c->len || !count_cmp(c, site[i].add + 4, to, strides[i], &site[i].cmp)) {
            printf("%s: No single loop bound for table %d\n", __FUNCTION__, i);
            return 0;
        }
        size_t n = c->b[site[i].cmp], start = site[i].value - c->base + (size_t)site[i].imm, k;
        size_t after = start + n * strides[i];
        if (after + strides[i] > c->len) return 0;
        for (k = 0; k < n && (i ? is_tagged(c, start + k * strides[i]) : is_chip(c, start + k * strides[i])); k++);
        int next = i ? is_tagged(c, after) : is_chip(c, after);
        for (int j = 0; j < 3; j++)
            if (after == site[j].value - c->base + (size_t)site[j].imm) next = 0;
        /* A table may only run into another of the three. */
        if (k != n || next) {
            printf("%s: Loop bound %zu does not match table %d\n", __FUNCTION__, n, i);
            return 0;
        }
        t[i] = (struct nand_table){ start, start + n * strides[i], strides[i] };
    }
    return 1;
}

/* Register-relative accesses into [lo, hi) other than the given sites. */
static int struct_accesses(const struct nand_ctx *c, size_t lo, size_t hi, const struct nand_site site[3]) {
    int hits = 0;
    for (size_t pc = 0; pc + 4 <= c->len; pc += 2) {
        unsigned rt;
        size_t lit = pc_literal(c, pc, &rt);
        if (lit == SIZE_MAX) continue;
        uint64_t v = nand_rd32(c->b + lit);
        if (v + 0x1000 < (uint64_t)c->base + lo || v >= (uint64_t)c->base + hi) continue;
        size_t q = pc + (thumb32(nand_rd16(c->b + pc)) ? 4 : 2);
        for (int n = 0; n < ACCESS_WINDOW && q + 4 <= c->len; n++) {
            int64_t off;
            if (reg_offset(c, q, rt, &off)) {
                int64_t tgt = (int64_t)v - c->base + off;
                int ours = 0;
                for (int i = 0; site && i < 3; i++) ours |= q == site[i].add;
                if (!ours && tgt >= (int64_t)lo && tgt < (int64_t)hi) hits++;
            }
            q += thumb32(nand_rd16(c->b + q)) ? 4 : 2;
        }
    }
    return hits;
}

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static int arm_ldr_pc(const uint8_t *b, size_t o, int rt, size_t *slot) {
    uint32_t w = nand_rd32(b + o);
    if ((w & 0xfffff000) != (0xe59f0000 | (uint32_t)rt << 12)) return 0;
    *slot = o + 8 + (w & 0xfff);
    return 1;
}

/* Append the tables after BSS and move the heap past them */
static int nand_grow_after_bss(struct iboot_img *iboot_in, uint32_t base, size_t need, size_t *at) {
    uint8_t *b = iboot_in->buf;
    size_t len = iboot_in->len, copy = 0, bss_lo = 0, bss_hi = 0, heap = 0;
    int nheap = 0;
    for (size_t o = 0x40; o + 20 <= 0x400 && o + 20 <= len; o += 4) {
        size_t s0, s1;
        if (arm_ldr_pc(b, o, 2, &s0) && nand_rd32(b + o + 4) == 0xe4903004 && nand_rd32(b + o + 8) == 0xe2522004)
            copy = s0;
        if (arm_ldr_pc(b, o, 0, &s0) && arm_ldr_pc(b, o + 4, 1, &s1) && nand_rd32(b + o + 8) == 0xe3a02000 &&
            nand_rd32(b + o + 12) == 0xe1500001 && nand_rd32(b + o + 16) == 0xb4802004) {
            bss_lo = s0;
            bss_hi = s1;
        }
    }
    if (!copy || !bss_lo || copy + 4 > len || bss_hi + 4 > len) return 0;
    uint32_t size = nand_rd32(b + copy), lo = nand_rd32(b + bss_lo), hi = nand_rd32(b + bss_hi);
    if (lo != base + size || hi <= lo || hi - base < len || (hi & 0xfff)) return 0;
    for (size_t o = 0; o + 4 <= len; o += 4)
        if (o != bss_hi && nand_rd32(b + o) == hi) { heap = o; nheap++; }
    if (nheap != 1) return 0;

    size_t start = hi - base, new_len = (start + need + 0xfff) & ~(size_t)0xfff;
    uint8_t *nb = realloc(b, new_len);
    if (!nb) return 0;
    memset(nb + len, 0, new_len - len);
    uint32_t v = (uint32_t)new_len;
    memcpy(nb + copy, &v, 4);
    v = base + (uint32_t)new_len;
    memcpy(nb + heap, &v, 4);
    iboot_in->buf = nb;
    iboot_in->len = new_len;
    *at = start;
    printf("%s: Tables placed after BSS at %#zx, copy size %#zx, heap base %#x\n", __FUNCTION__, base + start, new_len, v);
    return 1;
}

static int nand_patch(struct iboot_img *iboot_in, const struct nand_soc *soc, int *not_found) {
    static const size_t keylens[3] = { 4, 0x14, 0x14 };
    uint8_t *b = iboot_in->buf;
    uint32_t base = soc->base;
    struct nand_ctx c = { b, iboot_in->len, base, NULL, 0, soc->a5 };
    struct nand_table t[3];
    struct nand_site site[3];
    uint8_t *tables[3] = { NULL, NULL, NULL };
    size_t pool_lo = 0, pool_hi = 0, lengths[3], added[3];
    int ret = 0, by_struct = 0;

    c.nwords = c.len >= 4 ? (c.len - 4) / 4 + 1 : 0;
    c.sorted = malloc((c.nwords ? c.nwords : 1) * sizeof(*c.sorted));
    if (!c.sorted) return 0;
    for (size_t i = 0; i < c.nwords; i++)
        c.sorted[i] = (struct nand_word){ nand_rd32(b + 4 * i), 4 * i };
    qsort(c.sorted, c.nwords, sizeof(*c.sorted), nand_word_cmp);

    *not_found = 0;
    if (!find_tables(&c, &pool_lo, &pool_hi, t)) {
        if (!soc->a5 || !(by_struct = find_struct_tables(&c, t, site))) {
            *not_found = 1;
            goto out;
        }
    }
    for (int i = 0; i < 3; i++)
        if (!(tables[i] = merged(&c, &t[i], soc->donor[i], soc->ndonor[i], keylens[i], &lengths[i], &added[i])))
            goto out;
    if (!added[0] && !added[1] && !added[2]) {
        printf("%s: All chips already present, leaving the tables unchanged\n", __FUNCTION__);
        ret = 1;
        goto out;
    }

    size_t slot_off[MAX_OFFS];
    int slot_role[MAX_OFFS], slot_table[MAX_OFFS], nslots = 0, covered = 0;
    for (size_t o = pool_lo; !by_struct && o <= pool_hi; o += 4) {
        uint32_t w = nand_rd32(b + o);
        int hit_table[6], hit_role[6], nhits = 0;
        for (int i = 0; i < 3; i++) {
            if ((uint64_t)base + t[i].start == w) { hit_table[nhits] = i; hit_role[nhits++] = 0; }
            if ((uint64_t)base + t[i].end == w) { hit_table[nhits] = i; hit_role[nhits++] = 1; }
        }
        if (!nhits) continue;
        int role = literal_role(&c, o), match = -1, nmatch = 0;
        if (role < 0) {
            printf("%s: Cannot classify the literal at %#zx\n", __FUNCTION__, o);
            goto out;
        }
        for (int h = 0; h < nhits; h++)
            if (hit_role[h] == role) { match = h; nmatch++; }
        if (nmatch > 1) {
            printf("%s: Ambiguous literal at %#zx\n", __FUNCTION__, o);
            goto out;
        }
        if (nmatch) {
            slot_off[nslots] = o;
            slot_table[nslots] = hit_table[match];
            slot_role[nslots++] = role;
            covered |= 1 << (hit_table[match] * 2 + role);
        }
    }
    if (!by_struct && covered != 0x3f) {
        printf("%s: The lookup's literal pool is incomplete\n", __FUNCTION__);
        goto out;
    }
    for (int i = 0; by_struct && i < 3; i++) {
        size_t n = lengths[i] / t[i].stride;
        if (n > 0xff) {
            printf("%s: %zu entries do not fit the loop bound\n", __FUNCTION__, n);
            goto out;
        }
    }

    /* Zero padding ending on a page boundary that nothing points into. */
    size_t *regions = malloc((c.len / 0x1000 + 2) * 2 * sizeof(*regions)), nregions = 0;
    if (!regions) goto out;
    for (size_t o = 0; o < c.len;) {
        if (b[o]) { o++; continue; }
        size_t e = o, start = (o + 0x10 + 0xf) & ~(size_t)0xf, stop;
        while (e < c.len && !b[e]) e++;
        /* A5 data can start with a few zero bytes past the page boundary. */
        stop = c.a5 && e % 0x1000 < 0x10 ? e & ~(size_t)0xfff : e;
        if (stop % 0x1000 == 0 && stop > start && !nand_any_word_in(&c, (uint64_t)base + start, (uint64_t)base + stop) &&
            !(c.a5 && struct_accesses(&c, start, stop, NULL))) {
            regions[2 * nregions] = start;
            regions[2 * nregions++ + 1] = stop;
        }
        o = e;
    }
    /* The old tables are reusable if only the lookup points into them. */
    size_t lo = t[0].start, hi = t[0].end, span = 0;
    for (int i = 0; i < 3; i++) {
        if (t[i].start < lo) lo = t[i].start;
        if (t[i].end > hi) hi = t[i].end;
        span += t[i].end - t[i].start;
    }
    if (span == hi - lo) {
        int outside = 0;
        for (size_t k = nand_lower_bound(&c, (uint64_t)base + lo);
             k < c.nwords && c.sorted[k].value < (uint64_t)base + hi; k++)
            if (by_struct || c.sorted[k].off < pool_lo || c.sorted[k].off > pool_hi) outside = 1;
        if (by_struct && !outside) outside = struct_accesses(&c, lo, hi, site) != 0;
        if (!outside) {
            regions[2 * nregions] = lo;
            regions[2 * nregions++ + 1] = hi;
        }
    }

    /* addw/subw reach +-0xfff from the struct base. */
    size_t lim_lo = 0, lim_hi = SIZE_MAX;
    if (by_struct) {
        size_t sb = site[0].value - base;
        lim_lo = sb > 0xfff ? sb - 0xfff : 0;
        lim_hi = sb + 0xfff;
    }
    int order[3] = { 0, 1, 2 };
    for (int i = 1; i < 3; i++)
        for (int j = i; j > 0 && lengths[order[j]] > lengths[order[j - 1]]; j--) {
            int tmp = order[j]; order[j] = order[j - 1]; order[j - 1] = tmp;
        }
    size_t placed[3];
    int grow = 0;
    for (int n = 0; n < 3 && !grow; n++) {
        int i = order[n];
        size_t r;
        for (r = 0; r < nregions; r++) {
            size_t at = regions[2 * r];
            if (at < lim_lo) at = (lim_lo + 3) & ~(size_t)3;
            if (at <= lim_hi && at < regions[2 * r + 1] && regions[2 * r + 1] - at >= lengths[i]) {
                placed[i] = at;
                regions[2 * r] = (at + lengths[i] + 0xf) & ~(size_t)0xf;
                break;
            }
        }
        if (r == nregions) grow = 1;
    }
    free(regions);
    if (grow) {
        size_t need = 0, at;
        for (int i = 0; i < 3; i++) need += (lengths[i] + 0xf) & ~(size_t)0xf;
        if (by_struct || !nand_grow_after_bss(iboot_in, base, need, &at)) {
            printf("%s: No free space for %#zx bytes\n", __FUNCTION__, need);
            goto out;
        }
        b = iboot_in->buf;
        c.b = b;
        for (int i = 0; i < 3; i++) {
            placed[i] = at;
            at += (lengths[i] + 0xf) & ~(size_t)0xf;
        }
    }
    for (int n = 0; n < 3; n++)
        memcpy(b + placed[order[n]], tables[order[n]], lengths[order[n]]);
    if (by_struct) {
        for (int i = 0; i < 3; i++) {
            int64_t off = (int64_t)base + (int64_t)placed[i] - site[i].value;
            uint32_t imm = (uint32_t)(off < 0 ? -off : off);
            put16(b + site[i].add, (uint16_t)((off < 0 ? 0xf2a0 : 0xf200) | (imm >> 11 & 1) << 10 | site[i].rn));
            put16(b + site[i].add + 2, (uint16_t)((imm >> 8 & 7) << 12 | site[i].rd << 8 | (imm & 0xff)));
            b[site[i].cmp] = (uint8_t)(lengths[i] / t[i].stride);
        }
        printf("%s: Added %zu chip / %zu config / %zu timing entries, tables at %#x, %#x, %#x, "
               "struct base %#x, 3 offsets and 3 loop bounds rewritten\n",
               __FUNCTION__, added[0], added[1], added[2], base + (uint32_t)placed[0], base + (uint32_t)placed[1],
               base + (uint32_t)placed[2], site[0].value);
        ret = 1;
        goto out;
    }
    for (int s = 0; s < nslots; s++) {
        int i = slot_table[s];
        uint32_t v = base + (uint32_t)placed[i] + (slot_role[s] ? (uint32_t)lengths[i] : 0);
        memcpy(b + slot_off[s], &v, 4);
    }
    printf("%s: Added %zu chip / %zu config / %zu timing entries, tables at %#x, %#x, %#x, %d literals repointed\n",
           __FUNCTION__, added[0], added[1], added[2], base + (uint32_t)placed[0], base + (uint32_t)placed[1],
           base + (uint32_t)placed[2], nslots);
    ret = 1;
out:
    for (int i = 0; i < 3; i++) free(tables[i]);
    free(c.sorted);
    return ret;
}

static uint32_t bcond_target(const uint8_t *p, uint32_t addr) {
    uint16_t h1 = p[0] | p[1] << 8, h2 = p[2] | p[3] << 8;
    uint32_t s = (h1 >> 10) & 1;
    int32_t off = (int32_t)(s << 20 | ((h2 >> 11) & 1) << 19 | ((h2 >> 13) & 1) << 18 | (h1 & 0x3f) << 12 | (h2 & 0x7ff) << 1);
    if (s) off -= 1 << 21;
    return addr + 4 + off;
}

static int is_bl(const uint8_t *p) {
    return (p[1] & 0xf8) == 0xf0 && (p[3] & 0xd0) == 0xd0;
}

/* 4.1 and older iBoot reject later NAND signatures that 4.2+ iBoot and the 4.1 kernel accept */
static void nand_patch_signature(struct iboot_img *iboot_in) {
    static const char str[] = "[FTL:WRN] Incompatible Signature!";
    uint8_t *b = iboot_in->buf;
    uint32_t base = ib32_get_iboot_base_address(iboot_in->buf);
    uint8_t *s = memmem(b, (int)iboot_in->len, str, sizeof(str) - 1);
    if (!s) return;
    uint32_t va = base + (uint32_t)(s - b);
    for (size_t pool = 0; pool + 4 <= iboot_in->len; pool += 4) {
        uint32_t v;
        memcpy(&v, b + pool, 4);
        if (v != va) continue;
        for (size_t l = pool >= 0x400 ? pool - 0x400 : 0; l < pool; l += 2) {
            if ((b[l + 1] & 0xf8) != 0x48 || ((l + 4) & ~(size_t)3) + b[l] * 4 != pool) continue;
            if (l < 16 || !is_bl(b + l - 12) || b[l - 7] != 0xb2 || b[l - 5] != 0x42 || (b[l - 6] & 0xc7) != 0x80 ||
                (b[l - 3] & 0xfb) != 0xf0 || (b[l - 4] & 0xc0) || (b[l - 1] & 0xd0) != 0x80) continue;
            uint32_t at = base + (uint32_t)(l - 12);
            uint32_t ok = bcond_target(b + l - 4, base + (uint32_t)(l - 4));
            if ((b[l - 15] & 0xf8) == 0xf0 && (b[l - 13] & 0xd0) == 0x80 &&
                bcond_target(b + l - 16, base + (uint32_t)(l - 16)) == ok) {
                printf("%s: Signature check already skippable at %#x\n", __FUNCTION__, at);
                continue;
            }
            int32_t off = (int32_t)(ok - (at + 4));
            uint32_t sb = off < 0, i1 = (off >> 23) & 1, i2 = (off >> 22) & 1;
            uint16_t h1 = 0xf000 | sb << 10 | ((off >> 12) & 0x3ff);
            uint16_t h2 = 0x9000 | (!(i1 ^ sb)) << 13 | (!(i2 ^ sb)) << 11 | ((off >> 1) & 0x7ff);
            b[l - 12] = h1 & 0xff; b[l - 11] = h1 >> 8; b[l - 10] = h2 & 0xff; b[l - 9] = h2 >> 8;
            printf("%s: Skipping signature chip check at %#x -> %#x\n", __FUNCTION__, at, ok);
        }
    }
}

int ib32_patch_nand_chips(struct iboot_img *iboot_in) {
    printf("%s: Entering...\n", __FUNCTION__);
    nand_patch_signature(iboot_in);
    for (size_t i = 0; i < NELEM(nand_socs); i++) {
        const char *board = nand_socs[i].board;
        if (board && !memmem(iboot_in->buf, iboot_in->len, board, strlen(board))) continue;
        int not_found;
        int ret = nand_patch(iboot_in, &nand_socs[i], &not_found);
        if (!not_found) return ret;
    }
    printf("%s: NAND tables not found\n", __FUNCTION__);
    return 0;
}
