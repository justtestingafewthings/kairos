/*
 * Copyright 2013-2016, iH8sn0w. <iH8sn0w@iH8sn0w.com>
 *
 * This file is part of iBoot32Patcher.
 *
 * iBoot32Patcher is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * iBoot32Patcher is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with iBoot32Patcher.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <stdint.h>
#include "include/functions.h"
#include "compat.h"
#include "include/patchers.h"
#include "include/iBoot32Patcher.h"

bool ib32_image_contains(const struct iboot_img* image, const void* pointer, size_t size) {
    uintptr_t start = (uintptr_t)image->buf, address = (uintptr_t)pointer;
    return address >= start && address - start <= image->len &&
        size <= image->len - (address - start);
}

void* ib32_bl_search_down(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0xD000F000, 0xD000F800, 1);
}

void* ib32_bl_search_up(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0xD000F000, 0xD000F800, -1);
}

uint32_t ib32_sign_extend_11_32(uint32_t x) {
    const int bits = 11;
    uint32_t m = 1u << (bits - 1);
    return (x ^ m) - m;
}

uint32_t ib32_Resolve_BL_Long(uint32_t Offset, void* buff) {
    struct arm32_thumb_BL* bl = (struct arm32_thumb_BL*) buff;
    uint32_t low = bl -> offset2;
    low = low << 1;
    uint32_t Hi = bl -> offset;
    Hi = ib32_sign_extend_11_32(Hi);
    Hi = Hi << 12;
    Hi += low;
    uint32_t PC = Offset;
    PC += 0x4;
    return (Hi + PC);
}

void* ib32_Build_BL_Long(void* buff, uint32_t Target, uint32_t ins) {
    uint32_t PC = ins + 0x4;
    uint32_t offset = Target - PC;
    uint16_t High_Off = ib32_sign_extend_11_32(offset >> 12) - 0xff000;
    uint16_t Low_Off = (offset & 0xFFF) >> 1;
    struct arm32_thumb_BL* bl = (struct arm32_thumb_BL*) buff;
    bl->h = 0x0;
    bl->offset = High_Off;
    bl->padd = 0xf;
    bl->h2 = 0x1;
    bl->offset2 = Low_Off;
    bl->padd2 = 0xf;
    return (void*) buff;
}

void* ib32_Build_MOV(void* buff, uint8_t rd, uint8_t rs) {
    struct arm32_thumb_hi_reg_op* mov = (struct arm32_thumb_hi_reg_op*) buff;
    mov->rd = rd;
    mov->rs = rs;
    mov->h2 = 0x0;
    mov->h1 = 0x0;
    mov->op = 0x2;
    mov->pad = 0x11;
    return (void*) mov;
}

void* ib32_find_last_LDR_rd(uintptr_t start, size_t len, const uint8_t rd) {
    for(uintptr_t i = start; i > 0; i -= sizeof(uint16_t)) {
        void* prev_ldr = ib32_pattern_search((void*) i, len, 0x00004800, 0x0000F800, -2);
        struct arm32_thumb_LDR* ldr = (struct arm32_thumb_LDR*) prev_ldr;

        if(ldr == NULL) {
            break;
        } else if(ldr->rd == rd) {
            return (void*) prev_ldr;
        }
        i = ((uintptr_t) prev_ldr - sizeof(uint16_t));
    }
    return NULL;
}

void* ib32_find_next_bl_insn_to(struct iboot_img* iboot_in, uint32_t addr) {
    for(int i = 0; i < iboot_in->len - sizeof(uint32_t); i++) {
        void* possible_bl = ib32_resolve_bl32(iboot_in->buf + i);
        uint32_t resolved = (uintptr_t) IB32_FILE_OFFSET(iboot_in, possible_bl);
        if(resolved == addr) {
            return (void*) (iboot_in->buf + i);
        }
    }
    return NULL;
}

void* ib32_find_next_next_bl_insn_to(struct iboot_img* iboot_in, uint32_t addr) {
    for(int i = 0; i < iboot_in->len - sizeof(uint32_t); i++) {
        void* possible_bl = ib32_resolve_bl32(iboot_in->buf + i);
        uint32_t resolved = (uintptr_t) IB32_FILE_OFFSET(iboot_in, possible_bl);
        if(resolved == addr) {
            for(int j = i+1; j < iboot_in->len - sizeof(uint32_t); j++) {
                void* possible_bl = ib32_resolve_bl32(iboot_in->buf + j);
                uint32_t resolved = (uintptr_t) IB32_FILE_OFFSET(iboot_in, possible_bl);
                if(resolved == addr) {
                    return (void*) (iboot_in->buf + j);
                }
            }
        }
    }
    return NULL;
}

void* ib32_find_next_CMP_insn_with_value(void* start, size_t len, const uint8_t val) {
    for(size_t i = 0; i + 2 <= len; i += 2) {
        struct arm32_thumb* insn = (struct arm32_thumb*) (start + i);
        /* Bits 15-13 must be 001 too, or literal-pool data like 0x6c14 matches. */
        if(!insn->zero && !insn->z && insn->one && insn->op == ARM32_THUMB_CMP && insn->offset == val) {
            return (void*) insn;
        }
    }
    return NULL;
}

void* ib32_find_next_LDR_insn_with_str(struct iboot_img* iboot_in, char* in) {
    char *str_loc = memmem(iboot_in->buf, iboot_in->len, in, strlen(in));
    if(!str_loc) {
        printf("%s: Unable to find Address of string: %s\n", __FUNCTION__, in);
        return 0;
    }
    return ib32_find_next_LDR_insn_with_value(iboot_in, IB32_ADDRESS(iboot_in, str_loc));
}

void* ib32_find_next_LDR_insn_with_value(struct iboot_img* iboot_in, uint32_t value) {
    void* ldr_xref = (void*) memmem(iboot_in->buf, iboot_in->len, &value, sizeof(value));
    if(!ldr_xref) {
        printf("%s: Unable to find an LDR xref for 0x%X!\n", __FUNCTION__, value);
        return 0;
    }
    void* ldr_insn = ib32_ldr_to(ldr_xref);
    if(!ldr_insn) {
        printf("%s: Unable to resolve to LDR insn from xref %p!\n", __FUNCTION__, ldr_xref);
        return 0;
    }
    return ldr_insn;
}

void* ib32_find_next_MOV_insn(void* start, size_t len) {
    for(size_t i = 0; i + 2 <= len; i += 2) {
        struct arm32_thumb_hi_reg_op* candidate = (struct arm32_thumb_hi_reg_op*) (start + i);
        if(ib32_is_MOV_insn(start + i)) {
            return (void*) candidate;
        }
    }
    return NULL;
}

void* ib32_find_next_MOVT_insn(void* start, size_t len) {
    for(size_t i = 0; i + 4 <= len; i += 2) {
        struct arm32_thumb_MOVT* candidate = (struct arm32_thumb_MOVT*) (start + i);
        if(ib32_is_MOVT_insn(start + i)) {
            return (void*) candidate;
        }
    }
    return NULL;
}

void* ib32_find_next_MOVW_insn_with_value(void* start, size_t len, const uint16_t val) {
    for(size_t i = 0; i + 4 <= len; i += 2) {
        struct arm32_thumb_MOVW* candidate = (struct arm32_thumb_MOVW*) (start + i);
        if(ib32_is_MOVW_insn(start + i) && ib32_get_MOVW_val(candidate) == val) {
            return (void*) candidate;
        }
    }
    return NULL;
}

uint32_t ib32_get_iboot_base_address(void* iboot_buf) {
    if(iboot_buf) {
        return *(uint32_t*)(iboot_buf + 0x20) & ~0xFFFFF;
    }
    return 0;
}

/* Unknown versions pivot to the nearest interval, the older on a tie. */
const struct iboot_interval* ib32_nearest_iboot_interval(uint32_t vers, bool* exact) {
    const struct iboot_interval* best = NULL;
    uint32_t gap = UINT32_MAX;
    for(size_t i = 0; i < sizeof(iboot_intervals)/sizeof(struct iboot_interval); i++) {
        uint32_t low = (uint32_t)iboot_intervals[i].low, high = (uint32_t)iboot_intervals[i].high;
        uint32_t d = vers < low ? low - vers : vers > high ? vers - high : 0;
        if(d < gap) { gap = d; best = &iboot_intervals[i]; }
    }
    if(exact) *exact = gap == 0;
    return best;
}

int ib32_get_os_version(struct iboot_img* iboot_in) {
    return iboot_in->VERS ? ib32_nearest_iboot_interval(iboot_in->VERS, NULL)->os : 0;
}

uint16_t ib32_get_MOVW_val(struct arm32_thumb_MOVW* movw) {
    return (uint16_t) (((movw->imm4 << 4) + (movw->i << 3) + movw->imm3) << 8) + movw->imm8;
}

uint16_t ib32_get_MOVT_W_val(struct arm32_thumb_MOVT_W* movt_w) {
    return ib32_get_MOVW_val((struct arm32_thumb_MOVW*) movt_w);
}

bool ib32_has_kernel_load(struct iboot_img* iboot_in) {
    void* debug_enabled_str = ib32_memstr(iboot_in->buf, iboot_in->len, KERNELCACHE_PREP_STRING);

    return (bool) (debug_enabled_str != NULL);
}

bool ib32_has_recovery_console(struct iboot_img* iboot_in) {
    void* entering_recovery_str = ib32_memstr(iboot_in->buf, iboot_in->len, ENTERING_RECOVERY_CONSOLE);

    return (bool) (entering_recovery_str != NULL);
}

void* ib32_iboot_memmem(struct iboot_img* iboot_in, void* pat) {
    uint32_t new_pat = (uintptr_t) IB32_ADDRESS(iboot_in, pat);

    return (void*) memmem(iboot_in->buf, iboot_in->len, &new_pat, sizeof(uint32_t));
}

bool ib32_is_BW_insn(void* offset) {
    struct arm32_thumb_BW_T4* bw = (struct arm32_thumb_BW_T4*) offset;
    uintptr_t ptr = (uintptr_t) offset;
    if(bw->pad0 == 0x1E && bw->pad1 == 2 && bw->bit12 == 1 && (ptr & 1)) {
        return true;
    }
    return false;
}
bool ib32_is_MOV_insn(void* offset) {
    struct arm32_thumb_hi_reg_op* bw = (struct arm32_thumb_hi_reg_op*) offset;
    if(bw->pad == 0x11 && bw->op == 2) {
        return true;
    }
    return false;
}

bool ib32_is_LDRW_insn(void* offset) {
    struct arm32_thumb_LDR_T3* test = (struct arm32_thumb_LDR_T3*) offset;
    if(test->pad == 0xF8D) {
        return true;
    }
    return false;
}

bool ib32_is_MOVT_insn(void* offset) {
    struct arm32_thumb_MOVT* test = (struct arm32_thumb_MOVT*) offset;
    if(test->pad0 == 0x2C && test->pad1 == 0x1E && test->bit31 == 0) {
        return true;
    }
    return false;
}

bool ib32_is_MOVT_W_insn(void* offset) {
    struct arm32_thumb_MOVT_W* test = (struct arm32_thumb_MOVT_W*) offset;
    if(test->pad0 == 0x2C && test->pad1 == 0x1E && test->bit31 == 0) {
        return true;
    }
    return false;
}

bool ib32_is_MOVW_insn(void* offset) {
    struct arm32_thumb_MOVW* test = (struct arm32_thumb_MOVW*) offset;
    if(test->pad0 == 0x24 && test->pad1 == 0x1E && test->bit31 == 0) {
        return true;
    }
    return false;
}

bool ib32_is_IT_insn(void* offset) {
    struct arm32_thumb_IT_T1* it = (struct arm32_thumb_IT_T1*) offset;
    if(it->pad == 0xBF) {
        return true;
    }
    return false;
}

void* ib32_ldr_pcrel_search_up(const void* start_addr, int len) {
    char *caddr = (char*)start_addr;
    for (unsigned char i = 0; i< 0xff; i++) {
        len -=4;
        if (len < 0)
            return NULL;
        caddr -=4;

        uint32_t x = *(uint32_t*)caddr;
        if ((x & 0xF8FF0000) == (0x48000000 | (i<<16)))
            return (void*)(caddr+2);
        else if ((x & 0x0000F8FF) == (0x00004800 | i))
            return (void*)(caddr);
    }
    return NULL;
}

void* ib32_ldr_search_down(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0x00004800, 0x0000F800, 1);
}

void* ib32_ldr_search_up(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0x00004800, 0x0000F800, -1);
}

void* ib32_ldr32_search_up(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0x0000F8DF, 0x0000FFFF, -1);
}

void* ib32_ldr_to(const void* loc) {
    uintptr_t xref_target = (uintptr_t)loc;
    uintptr_t i = xref_target;
    uintptr_t min_addr = xref_target - 0x420;
    for(; i > min_addr; i -= 2) {
        i = (uintptr_t)ib32_ldr_search_up((void*)i, i - min_addr);
        if (i == 0) {
            break;
        }
        if (i & 1) { /* the search is bytewise */
            i++;
            continue;
        }

        uint32_t dw = *(uint32_t*)i;
        uintptr_t ldr_target = ((i + 4) & ~3) + ((dw & 0xff) << 2);
        if (ldr_target == xref_target) {
            return (void*)i;
        }
    }

    min_addr = xref_target - 0x1000;
    for(i = xref_target; i > min_addr; i -= 4) {
        i = (uintptr_t)ib32_ldr32_search_up((void*)i, i - min_addr);
        if (i == 0) {
            break;
        }
        uint32_t dw = *(uint32_t*)i;
        uintptr_t ldr_target = ((i + 4) & ~3) + ((dw >> 16) & 0xfff);
        if (ldr_target == xref_target) {
            return (void*)i;
        }
    }
    return NULL;
}

void* ib32__memmem(const void* mem, int size, const void* pat, int size2) {
    char* cmem = (char*)mem;
    const char* cpat = (const char*)pat;
    if (size < 0 || size2 < 0 || size2 > size) return NULL;
    for (int i = 0; i <= size - size2; i++) {
        for (int j = 0; j < size2; ++j) {
            if (cmem[i + j] != cpat[j])
                goto next;
        }
        return (void*)(cmem + i);
    next:
        continue;
    }
    return NULL;
}

void* ib32_memstr(const void* mem, size_t size, const char* str) {
    return (void*) memmem(mem, size, str, strlen(str));
}

void* ib32_pattern_search(const void* addr, int len, int pattern, int mask, int step) {
    char* caddr = (char*)addr;
    if (len <= 0)
        return NULL;
    if (step < 0) {
        len = -len;
        len &= ~-(step+1);
    } else {
        len &= ~(step-1);
    }
    for (int i = 0; i != len; i += step) {
        uint32_t x = *(uint32_t*)(caddr + i);
        if ((x & mask) == pattern)
            return (void*)(caddr + i);
    }
    return NULL;
}

void* ib32_push_r4_r7_lr_search_up(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0x0000B590, 0x0000FFFF, -2);
}

void* ib32_push_r4_to_r7_lr_search_up(const void* start_addr, int len) {
    return ib32_pattern_search(start_addr, len, 0x0000B5F0, 0x0000FFFF, -2);
}

void* ib32_pop_search(const void* start_addr, int len, int searchup) {
    return ib32_pattern_search(start_addr, len, 0b1011110<<9, 0xFE<<8, 2 - 4 * (searchup!=0));
}

void* ib32_push_search(const void* start_addr, int len, int searchup) {
    return ib32_pattern_search(start_addr, len, 0b1011010<<9, 0xFE<<8, 2 - 4 * (searchup!=0));
}

void* ib32_branch_thumb_unconditional_search(const void* start_addr, int len, int searchup) {
    return ib32_pattern_search(start_addr, len, 0b11100<<11, 0b11111<<11, 2 - 4 * (searchup!=0));
}

void* ib32_branch_thumb_conditional_search(const void* start_addr, int len, int searchup) {
    return ib32_pattern_search(start_addr, len, 0b1101<<12, 0b1111<<12, 2 - 4 * (searchup!=0));
}

void* ib32_branch_search(const void* start_addr, int len, int searchup) {
    void *ret = 0;
    void *tmp = 0;
    if ((tmp = ib32_branch_thumb_unconditional_search(start_addr, len, searchup))){
        if (!ret || ((!searchup && tmp < ret) || (searchup && tmp > ret)))
            ret = tmp;
    }else if ((tmp = ib32_branch_thumb_conditional_search(start_addr, len, searchup))){
        if (!ret || ((!searchup && tmp < ret) || (searchup && tmp > ret)))
            ret = tmp;
    }
    return ret;
}


/* Taken from saurik's substrate framework. (See Hooker.cpp) */
void* ib32_resolve_bl32(const void* bl) {
    union {
        uint16_t value;

        struct {
            uint16_t immediate : 10;
            uint16_t s : 1;
            uint16_t : 5;
        };
    } bits = {*(uint16_t*)bl};

    union {
        uint16_t value;

        struct {
            uint16_t immediate : 11;
            uint16_t j2 : 1;
            uint16_t x : 1;
            uint16_t j1 : 1;
            uint16_t : 2;
        };
    } exts = {((uint16_t*)bl)[1]};

    int32_t jump = 0;
    jump |= bits.s << 24;
    jump |= (~(bits.s ^ exts.j1) & 0x1) << 23;
    jump |= (~(bits.s ^ exts.j2) & 0x1) << 22;
    jump |= bits.immediate << 12;
    jump |= exts.immediate << 1;
    jump |= exts.x;
    jump = (int32_t)((uint32_t)jump << 7) >> 7;

    return (void*) (bl + 4 + jump);
}

void ib32_set_MOVT_W_insn_val(void* offset, uint8_t rd, uint16_t val) {
    struct arm32_thumb_MOVT_W* movt_w = (struct arm32_thumb_MOVT_W*) offset;
    memset(movt_w, 0, sizeof(struct arm32_thumb_MOVT_W));

    movt_w->pad0 = 0x2C;
    movt_w->pad1 = 0x1E;
    movt_w->rd = rd;
    movt_w->imm4 = (val >> 12);
    val &= ~(movt_w->imm4 << 12);
    movt_w->imm3 = (val >> 8);
    val &= ~(movt_w->imm3 << 8);
    movt_w->imm8 = val;

    if(ib32_get_MOVT_W_val(movt_w) != val) {
        movt_w->i = 1;
    }
}

void ib32_set_MOVW_insn_val(void* offset, uint8_t rd, uint16_t val) {
    struct arm32_thumb_MOVW* movw = (struct arm32_thumb_MOVW*) offset;
    memset(movw, 0, sizeof(struct arm32_thumb_MOVW));

    movw->pad0 = 0x24;
    movw->pad1 = 0x1E;
    movw->rd = rd;
    movw->imm4 = (val >> 12);
    val &= ~(movw->imm4 << 12);
    movw->imm3 = (val >> 8);
    val &= ~(movw->imm3 << 8);
    movw->imm8 = val;

    if(ib32_get_MOVW_val(movw) != val) {
        movw->i = 1;
    }
}

uint32_t ib32_get_iBoot_type(struct iboot_img* iboot_in) {
    const char *banner = (const char*)iboot_in->buf + 0x200;
    uint32_t type;
    /* iOS 10 names iBSS and iBEC by stage. */
    if (!memcmp(banner, "iBootStage1", 11)) banner = "iBSS";
    else if (!memcmp(banner, "iBootStage2", 11)) banner = "iBEC";
    memcpy(&type, banner, sizeof(type));
    return type;
}
