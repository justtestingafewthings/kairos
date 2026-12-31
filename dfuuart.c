/* Early debug_enable_uarts patch, GPL-3.0-or-later.
 * Based on Nyan Satan's https://nyansatan.github.io/dfu-uart/ analysis. */
#include "dfuuart.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t du_half(const uint8_t *b, size_t p) {
    return (uint16_t)b[p] | (uint16_t)b[p + 1] << 8;
}
static uint32_t du_word(const uint8_t *b, size_t p) {
    return (uint32_t)b[p] | (uint32_t)b[p + 1] << 8 |
           (uint32_t)b[p + 2] << 16 | (uint32_t)b[p + 3] << 24;
}
static size_t du_call(const uint8_t *b, size_t n, size_t p) {
    if (p > n || n - p < 4) return SIZE_MAX;
    unsigned a = du_half(b, p), v = du_half(b, p + 2);
    if ((a & 0xf800) != 0xf000 || (v & 0xd000) != 0xd000) return SIZE_MAX;
    unsigned s = (a >> 10) & 1;
    uint32_t imm = s << 24 | (1 ^ ((v >> 13 & 1) ^ s)) << 23 |
                   (1 ^ ((v >> 11 & 1) ^ s)) << 22 |
                   (a & 1023) << 12 | (v & 2047) << 1;
    int64_t target = (int64_t)p + 4 + (int64_t)imm - (s ? 0x2000000 : 0);
    return target >= 0x340 && (uint64_t)target < n ? (size_t)target : SIZE_MAX;
}
static int du_setter(const uint8_t *b, size_t n, size_t p, uint32_t base) {
    if (p > n || n - p < 10) return 0;
    unsigned literal = du_half(b,p), load = du_half(b,p+2),
             combine = du_half(b,p+4), store = du_half(b,p+6);
    if ((literal & 0xf800) != 0x4800 || (load & 0xffc0) != 0x6800 ||
        (combine & 0xffc7) != 0x4300 || (store & 0xffc7) != 0x6000 ||
        du_half(b,p+8) != 0x4770) return 0;
    unsigned address = (literal >> 8) & 7, temp = load & 7;
    if (!address || !temp || temp == address || ((load >> 3) & 7) != address ||
        ((combine >> 3) & 7) != temp || ((store >> 3) & 7) != address) return 0;
    size_t slot = ((p + 4) & ~(size_t)3) + (literal & 255) * 4;
    if (slot > n || n - slot < 4) return 0;
    uint32_t pointer = du_word(b,slot);
    /* UART state may lie in BSS beyond the file. Exclude MMIO addresses. */
    return !(pointer & 3) && pointer >= base && pointer - base < 16*1024*1024;
}
/* p is the setter call, next the instruction after it */
static int du_argument(const uint8_t *b, size_t n, size_t p, size_t next) {
    if (p < 0x350 || p > n || n - p < 2 || du_call(b,n,next) == SIZE_MAX) return 0;
    unsigned value = du_half(b,p-2);
    /* iPhone OS 1.0 LLB reads the GPIO value through the stack */
    unsigned copy = du_half(b,p-4);
    if ((copy & 0xfff8) == 0x4668 && du_call(b,n,p-8) != SIZE_MAX) {
        unsigned a = du_half(b,p-12), c = du_half(b,p-10);
        if (!((a == 0x4669 && c == 0x2001) || (a == 0x2001 && c == 0x4669))) return 0;
        return value == 0x2003 || value == (0x7800 | (copy & 7) << 3);
    }
    if (du_call(b,n,p-6) == SIZE_MAX) return 0;
    unsigned a = du_half(b,p-10), c = du_half(b,p-8);
    if (a == 0x2001) { a = c; }
    else if (c != 0x2001) return 0;
    unsigned reg, displacement;
    if ((a & 0xff87) == 0x4601) { reg = (a >> 3) & 15; displacement = 0; }
    else if ((a & 0xfe07) == 0x1c01) { reg = (a >> 3) & 7; displacement = (a >> 6) & 7; }
    else return 0;
    if (reg > 7) return 0;
    if (value == 0x2003) return 1; /* Already forced, same verified call chain. */
    return (value & 0xf807) == 0x7800 && ((value >> 3) & 7) == reg &&
           ((value >> 6) & 31) == displacement;
}
static size_t du_literal(const uint8_t *b, size_t n, size_t p, unsigned *reg) {
    unsigned h = du_half(b,p);
    if ((h & 0xf800) != 0x4800) return SIZE_MAX;
    size_t slot = ((p + 4) & ~(size_t)3) + (h & 255) * 4;
    if (slot > n || n - slot < 4) return SIZE_MAX;
    *reg = (h >> 8) & 7;
    return slot;
}
/* blx rM, rM loaded with the setter earlier in the function */
static size_t du_blx_setter(const uint8_t *b, size_t n, size_t p, uint32_t base) {
    unsigned h = du_half(b,p);
    if ((h & 0xffc7) != 0x4780) return SIZE_MAX;
    unsigned target = (h >> 3) & 15, reg;
    if (target > 7) return SIZE_MAX;
    for (size_t q = p - 2; q >= 0x340 && q + 0x80 > p; q -= 2) {
        size_t slot = du_literal(b,n,q,&reg);
        if (slot == SIZE_MAX || reg != target) continue;
        uint32_t pointer = du_word(b,slot);
        if (!(pointer & 1) || pointer - 1 < base || pointer - 1 - base >= n) return SIZE_MAX;
        size_t setter = pointer - 1 - base;
        return du_setter(b,n,setter,base) ? setter : SIZE_MAX;
    }
    return SIZE_MAX;
}
static int du_thumb_string(const uint8_t *b, size_t n, size_t p, uint32_t base) {
    unsigned reg;
    size_t slot = du_literal(b,n,p,&reg);
    if (slot == SIZE_MAX || reg) return 0;
    uint32_t pointer = du_word(b,slot);
    return pointer >= base && pointer - base <= n - sizeof("debug-uarts") &&
           !memcmp(b + (pointer - base), "debug-uarts", sizeof("debug-uarts"));
}
static int du_r1_writer(unsigned h) {
    return (h & 0xff00) == 0x2100 || (h & 0xff87) == 0x4601 || (h & 0xffc7) == 0x1c01;
}
/* ldr r0,="debug-uarts" and r1 in either order, then bl env_get_uint; p is the setter call */
static int du_nvram_argument(const uint8_t *b, size_t n, size_t p, uint32_t base, size_t *getter) {
    if (p < 0x348) return 0;
    int forced = du_word(b,p-4) == 0xbf002003;
    size_t call = forced ? SIZE_MAX : du_call(b,n,p-4);
    if (!forced && call == SIZE_MAX) return 0;
    if (!du_thumb_string(b,n,p-6,base) &&
        !(du_thumb_string(b,n,p-8,base) && du_r1_writer(du_half(b,p-6)))) return 0;
    *getter = call;
    return 1;
}
static size_t du_a64_call(const uint8_t *b, size_t n, size_t p) {
    if (p > n || n - p < 4) return SIZE_MAX;
    uint32_t op = du_word(b,p);
    if ((op & 0xfc000000) != 0x94000000) return SIZE_MAX;
    int64_t offset = (int64_t)(op & 0x3ffffff) - ((op & 0x2000000) ? 0x4000000 : 0);
    int64_t target = (int64_t)p + offset * 4;
    return target >= 0x340 && (uint64_t)target < n ? (size_t)target : SIZE_MAX;
}
static int du_a64_setter(const uint8_t *b, size_t n, size_t p) {
    if (p > n || n - p < 20) return 0;
    uint32_t page=du_word(b,p),load=du_word(b,p+4),combine=du_word(b,p+8),store=du_word(b,p+12);
    unsigned address=page&31,temp=load&31;
    if ((page&0x9f000000)!=0x90000000 || (load&0xffc00000)!=0xb9400000 ||
        ((load>>5)&31)!=address || temp==31 || temp==0 || address==31 ||
        combine!=(0x2a000000|(temp<<5)|temp) ||
        store!=(0xb9000000|(load&0x3fffff)) || du_word(b,p+16)!=0xd65f03c0) return 0;
    unsigned raw=((page>>5)&0x7ffff)<<2|((page>>29)&3);
    int64_t delta=(int64_t)raw-((raw&0x100000)?0x200000:0);
    int64_t global=(int64_t)(p&~(size_t)4095)+delta*4096+((load>>10)&0xfff)*4;
    return global>=0x340 && (uint64_t)global<n+16*1024*1024;
}
static int du_a64_argument(const uint8_t *b, size_t n, size_t p) {
    if (p<0x350 || p>n || n-p<8 || du_a64_call(b,n,p-8)==SIZE_MAX ||
        du_a64_call(b,n,p+4)==SIZE_MAX) return 0;
    uint32_t value=du_word(b,p-4),a=du_word(b,p-16),c=du_word(b,p-12);
    if (a==0x52800020 || a==0x320003e0) a=c;
    else if (c!=0x52800020 && c!=0x320003e0) return 0;
    unsigned reg,offset;
    if ((a&0xffe0ffff)==0xaa0003e1) {reg=(a>>16)&31;offset=0;}
    else if ((a&0xffc0001f)==0x91000001) {reg=(a>>5)&31;offset=(a>>10)&0xfff;}
    else return 0;
    if (reg==31) return 0;
    if (value==0x52800060) return 1;
    return (value&0xffc0001f)==0x39400000 && ((value>>5)&31)==reg &&
           ((value>>10)&0xfff)==offset;
}
/* arm64e: the same GPIO read and setter call, with other code around them. */
static int du_a64e_argument(const uint8_t *b, size_t n, size_t p) {
    uint32_t value=du_word(b,p-4);
    if ((value&0xffc0001f)!=0x39400000 && value!=0x52800060) return 0; /* LDRB W0 or forced */
    for (size_t q=p-8;q>p-0x38 && q>=0x360;q-=4) {
        if (du_a64_call(b,n,q)==SIZE_MAX) continue;
        for (size_t a=q-4;a>=q-0x18;a-=4)
            if (du_word(b,a)==0x52800020 || du_word(b,a)==0x320003e0) return 1;
        return 0;
    }
    return 0;
}
static int du_a64_string(const uint8_t *b, size_t n, size_t q) {
    uint32_t load = du_word(b,q), next = du_word(b,q+4);
    unsigned raw = ((load >> 5) & 0x7ffff) << 2 | ((load >> 29) & 3);
    int64_t delta = (int64_t)raw - ((raw & 0x100000) ? 0x200000 : 0), string;
    if ((load & 0x9f00001f) == 0x10000000 && next == 0xd503201f) string = (int64_t)q + delta;
    else if ((load & 0x9f00001f) == 0x90000000 && (next & 0xffc003ff) == 0x91000000)
        string = (int64_t)(q & ~(size_t)4095) + delta * 4096 + ((next >> 10) & 0xfff);
    else return 0;
    return string >= 0x340 && (uint64_t)string <= n - sizeof("debug-uarts") &&
           !memcmp(b + string, "debug-uarts", sizeof("debug-uarts"));
}
/* Argument setup that cannot branch or write x0 */
static int du_a64_setup(uint32_t op) {
    if (op == 0xd503201f) return 1;
    if (!(op & 31)) return 0;
    return (op & 0x1f800000) == 0x12800000 || (op & 0x1f000000) == 0x11000000 ||
           (op & 0x1f000000) == 0x10000000 || (op & 0x1f200000) == 0x0a000000;
}
/* x0="debug-uarts", other arguments, then bl env_get_uint; p is the setter call */
static int du_a64_nvram_argument(const uint8_t *b, size_t n, size_t p, size_t *getter) {
    if (p < 0x370) return 0;
    int forced = du_word(b,p-4) == 0x52800060;
    size_t call = forced ? SIZE_MAX : du_a64_call(b,n,p-4);
    if (!forced && call == SIZE_MAX) return 0;
    for (size_t q = p - 12; q + 40 >= p; q -= 4) {
        if (du_a64_string(b,n,q)) { *getter = call; return 1; }
        if (!du_a64_setup(du_word(b,q+4))) return 0;
    }
    return 0;
}
/* Whether the image reads debug-uarts from NVRAM */
static int du_stage2(const uint8_t *b, size_t n) {
    static const size_t at[] = {0x200, 0x280}; /* 0x280 in mBoot-era headers */
    for (unsigned i = 0; i < 2; i++) {
        const char *banner = (const char *)b + at[i];
        if (!strncmp(banner,"iBEC for ",9) || !strncmp(banner,"iBootStage2 for ",16) ||
            !strncmp(banner,"iBoot for ",10)) return 1;
        if (!strncmp(banner,"iBSS for ",9)) /* stage 1 from iBoot-1219 (iOS 5) */
            return !memcmp(b+0x280,"iBoot-",6) && strtoul((const char *)b+0x286,NULL,10) < 1219;
        if (!strncmp(banner,"LLB for ",8) || !strncmp(banner,"iBootStage1 for ",16)) return 0;
    }
    for (size_t p = 0x40; p + sizeof("debug-uarts") <= n; p++) /* IMG2, no banner */
        if (!memcmp(b+p,"debug-uarts",sizeof("debug-uarts"))) return 1;
    return 0;
}
#define DU_MAX_NVRAM 8
struct du_sites {
    size_t early, early_setter, nvram[DU_MAX_NVRAM], nvram_setter, getter;
    unsigned count;
    int ambiguous;
};
static void du_early(struct du_sites *s, size_t at, size_t setter) {
    if (s->early != SIZE_MAX && s->early != at) s->ambiguous = 1;
    s->early = at; s->early_setter = setter;
}
static void du_nvram(struct du_sites *s, size_t at, size_t setter, size_t getter) {
    if (s->count && (setter != s->nvram_setter ||
                     (getter != SIZE_MAX && s->getter != SIZE_MAX && getter != s->getter)))
        s->ambiguous = 1;
    if (s->count == DU_MAX_NVRAM) { s->ambiguous = 1; return; }
    s->nvram[s->count++] = at; s->nvram_setter = setter;
    if (getter != SIZE_MAX) s->getter = getter;
}
static int du_is_nvram(const struct du_sites *s, size_t at) {
    for (unsigned i = 0; i < s->count; i++) if (s->nvram[i] == at) return 1;
    return 0;
}
static int du_apply(uint8_t *b, size_t n, const struct du_sites *s, const uint8_t *early_op,
                    size_t early_width, const uint8_t *nvram_op, size_t nvram_width, const char *arch) {
    if (s->ambiguous) {
        fprintf(stderr,"[!] Ambiguous %s UART initialization, no changes made\n",arch);
        return -1;
    }
    int stage2 = du_stage2(b,n);
    if (stage2 ? !s->count : s->early == SIZE_MAX) {
        fprintf(stderr,"[!] Could not validate %s %s UART initialization, no changes made\n",
                arch,stage2?"debug-uarts":"early");
        return -1;
    }
    if (s->early != SIZE_MAX) {
        printf("[+] %s early UART call forced to mode 3 at 0x%zx (setter 0x%zx)%s\n",arch,
               s->early,s->early_setter,memcmp(b+s->early,early_op,early_width)?"":", already enabled");
        memcpy(b+s->early,early_op,early_width);
    }
    for (unsigned i = 0; i < s->count; i++) {
        size_t at = s->nvram[i];
        printf("[+] %s debug-uarts value forced to mode 3 at 0x%zx (setter 0x%zx)%s\n",arch,
               at,s->nvram_setter,memcmp(b+at,nvram_op,nvram_width)?"":", already enabled");
        memcpy(b+at,nvram_op,nvram_width);
    }
    return 0;
}
static const struct du_sites du_none = {SIZE_MAX,SIZE_MAX,{0},SIZE_MAX,SIZE_MAX,0,0};
static int du_a64_patch(uint8_t *b,size_t n) {
    if (memcmp(b+0x200,"iBoot",5) && memcmp(b+0x280,"iBoot",5)) {
        fputs("[!] Early UART patch requires a decrypted iBoot image\n",stderr);
        return -1;
    }
    struct du_sites s = du_none;
    for (int variant = 0; variant < 2 && s.early == SIZE_MAX; variant++)
        for (size_t p = 0x350, getter; p + 8 <= n; p += 4) {
            size_t target = du_a64_call(b,n,p);
            if (target == SIZE_MAX || !du_a64_setter(b,n,target)) continue;
            if (!variant && du_a64_nvram_argument(b,n,p,&getter)) { du_nvram(&s,p-4,target,getter); continue; }
            if (du_is_nvram(&s,p-4)) continue; /* a forced read looks like a forced early call */
            if (variant ? du_a64e_argument(b,n,p) : du_a64_argument(b,n,p)) du_early(&s,p-4,target);
        }
    static const uint8_t op[4] = {0x60,0x00,0x80,0x52}; /* mov w0,#3 */
    return du_apply(b,n,&s,op,4,op,4,"ARM64");
}
int dfu_uart_patch(void *buffer, size_t length) {
    uint8_t *b = buffer;
    if (!b || length < 0x340 || length > 16*1024*1024) return -1;
    if (du_word(b,0) != 0xea00000e) return du_a64_patch(b,length);
    if (du_word(b,4) != 0xe59ff018) {
        fputs("[!] Early UART patch requires an unpacked Thumb bootloader\n",stderr);
        return -1;
    }
    uint32_t entry = du_word(b,0x20);
    if (entry < 0x40 || ((entry - 0x40) & 0xfff)) return -1;
    uint32_t base = entry - 0x40;
    struct du_sites s = du_none;
    for (size_t p = 0x348, getter; p + 4 <= length; p += 2) {
        size_t target = du_call(b,length,p);
        if (target != SIZE_MAX && du_setter(b,length,target,base)) {
            if (p + 8 <= length && du_argument(b,length,p,p+4)) du_early(&s,p-2,target);
            if (du_nvram_argument(b,length,p,base,&getter)) du_nvram(&s,p-4,target,getter);
        } else if ((target = du_blx_setter(b,length,p,base)) != SIZE_MAX &&
                   du_argument(b,length,p,p+2)) du_early(&s,p-2,target);
    }
    /* movs r0,#3 over the ldrb; movs r0,#3; nop over bl env_get_uint */
    static const uint8_t early[2] = {0x03,0x20}, nvram[4] = {0x03,0x20,0x00,0xbf};
    return du_apply(b,length,&s,early,2,nvram,4,"Thumb");
}
