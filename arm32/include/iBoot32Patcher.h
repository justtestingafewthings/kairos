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

#ifndef IBOOT32PATCHER_H
#define IBOOT32PATCHER_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define bswap32 __builtin_bswap32
#define bswap16 __builtin_bswap16

#define IB32_FILE_OFFSET(iboot_in, x) ((uintptr_t)(x) - (uintptr_t)(iboot_in)->buf)
#define IB32_ADDRESS(iboot_in, x) (IB32_FILE_OFFSET(iboot_in, x) + ib32_get_iboot_base_address((iboot_in)->buf))

#define IMAGE3_MAGIC 'Img3'
#define IBOOT_VERS_STR_OFFSET 0x286
#define IBOOT32_RESET_VECTOR_BYTES bswap32(0x0E0000EA)

struct iboot_img {
	void* buf;
	size_t len;
	uint32_t VERS;
} __attribute__((packed));

struct iboot32_cmd_t {
	uint32_t cmd_str_ptr;
	uint32_t cmd_ptr;
	uint32_t cmd_desc_str_ptr;
} __attribute__((packed));

struct iboot64_cmd_t {
	uintptr_t cmd_str_ptr;
	uintptr_t cmd_ptr;
	uintptr_t cmd_desc_str_ptr;
} __attribute__((packed));

struct iboot_interval {
	int low, high, os;
} __attribute__((packed));

static const struct iboot_interval iboot_intervals[] = {
	{320, 572, 2},
	{573, 817, 3},
	{872, 1072, 4},
	{1218, 1220, 5},
	{1537, 1537, 6},
	{1940, 1940, 7},
	{2261, 2261, 8},
	{2817, 2817, 9},
	{3393, 3406, 10},
};

/* iPhone OS 2.0 betas 2-3 still load IMG2 images and patch like iPhone OS 1. */
static inline int ib32_img2_beta(uint32_t vers) { return vers >= 294 && vers <= 304; }

uint32_t ib32_get_iboot_base_address(void* iboot_buf);

#endif
