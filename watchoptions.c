#include "watchoptions.h"

static uint16_t rd16(const struct iboot64_img* img, size_t off) {
	const uint8_t* b = img->buf;
	return b[off] | (uint16_t)b[off + 1] << 8;
}

static uint32_t rd32(const struct iboot64_img* img, size_t off) {
	return rd16(img, off) | (uint32_t)rd16(img, off + 2) << 16;
}

static void wr16(struct iboot64_img* img, size_t off, uint16_t value) {
	uint8_t* b = img->buf;
	b[off] = value;
	b[off + 1] = value >> 8;
}

static void wr32(struct iboot64_img* img, size_t off, uint32_t value) {
	wr16(img, off, value);
	wr16(img, off + 2, value >> 16);
}

static size_t find_string(const struct iboot64_img* img, const char* s) {
	size_t n = strlen(s) + 1;
	const uint8_t* b = img->buf;
	for(size_t p = 0; n <= img->len && p <= img->len - n; p++)
		if(!memcmp(b + p, s, n))
			return p;
	return SIZE_MAX;
}

static size_t width(uint16_t h) {
	return (h & 0xf800) >= 0xe800 ? 4 : 2;
}

static int is_bl(const struct iboot64_img* img, size_t p) {
	return p + 4 <= img->len && (rd16(img, p) & 0xf800) == 0xf000 &&
		(rd16(img, p + 2) & 0xd000) == 0xd000;
}

static size_t literal(const struct iboot64_img* img, size_t p, unsigned* reg) {
	if(p + 2 > img->len)
		return SIZE_MAX;
	uint16_t h = rd16(img, p);
	size_t pc = (p + 4) & ~(size_t)3, loc;
	if((h & 0xf800) == 0x4800) {
		loc = pc + (h & 0xff) * 4;
		*reg = (h >> 8) & 7;
	} else if((h == 0xf8df || h == 0xf85f) && p + 4 <= img->len) {
		uint16_t l = rd16(img, p + 2);
		if(h == 0xf85f && (l & 0xfff) > pc)
			return SIZE_MAX;
		loc = h == 0xf8df ? pc + (l & 0xfff) : pc - (l & 0xfff);
		*reg = l >> 12;
	} else
		return SIZE_MAX;
	return loc <= img->len - 4 ? loc : SIZE_MAX;
}

static size_t ref(const struct iboot64_img* img, size_t target, size_t start, unsigned* reg,
	size_t* lit) {
	if(target >= img->len)
		return SIZE_MAX;
	for(size_t p = start; p + 4 <= img->len; p += 2) {
		size_t l = literal(img, p, reg);
		if(l != SIZE_MAX && rd32(img, l) == img->base + target) {
			*lit = l;
			return p;
		}
	}
	return SIZE_MAX;
}

static size_t function_start(const struct iboot64_img* img, size_t at) {
	size_t lower = at > 128 ? at - 128 : 0;
	for(size_t p = at & ~(size_t)1; p >= lower + 2;) {
		p -= 2;
		// PUSH {...,lr}; ADD r7,sp,#frame.
		if((rd16(img, p) & 0xff00) == 0xb500 && (rd16(img, p + 2) & 0xff00) == 0xaf00)
			return p;
		// Early S0 wrappers set arguments before the frame pointer.
		if((rd16(img, p) & 0xff00) == 0xb500) {
			for(size_t q = p + 2; q + 2 <= img->len && q <= p + 8;
				q += width(rd16(img, q))) {
				uint16_t h = rd16(img, q);
				if((h & 0xff00) == 0xaf00 || (rd16(img, p) == 0xb580 && h == 0x466f))
					return p;
				if((h & 0xf800) != 0x4800 && (h & 0xf800) != 0x2000 &&
					(h & 0xff00) != 0x4600 && (h & 0xf800) != 0x2800)
					break;
			}
		}
	}
	return SIZE_MAX;
}

int watch_debug_patch(struct iboot64_img* img) {
	size_t str = find_string(img, "debug-enabled"), l;
	unsigned reg;
	size_t x = ref(img, str, 0, &reg, &l);
	if(x == SIZE_MAX)
		return -1;
	size_t limit = x + 64 < img->len ? x + 64 : img->len;
	unsigned calls = 0;
	for(size_t p = x; p + 6 <= limit; p += width(rd16(img, p))) {
		if(!is_bl(img, p))
			continue;
		if(++calls != 2)
			continue;
		// The second call checks the 0x20 debug permission.
		int permission_arg = p >= 2 && rd16(img, p - 2) == 0x2020;
		if(!permission_arg && p >= 4 && rd16(img, p - 4) == 0x2020 &&
			rd16(img, p - 2) == 0x2100)
			permission_arg = 1;
		uint16_t after = rd16(img, p + 4);

		int cbz_update = p + 12 <= img->len && (after & 0xfd07) == 0xb100 &&
			(rd16(img, p + 6) & 0xff00) == 0x9800 &&
			rd16(img, p + 8) == 0x2101 &&
			rd16(img, p + 10) == 0x6001 &&
			p + 8 + ((after >> 3) & 31) * 2 +
				((after >> 9) & 1) * 64 == p + 12;
		if(!permission_arg || (after != 0x2801 && !cbz_update))
			return -1;
		wr16(img, p, 0x2001); // movs r0, #1
		wr16(img, p + 2, 0xbf00);
		LOG("Enabled Thumb kernel debug at 0x%zx\n", p);
		return 0;
	}
	return -1;
}

static size_t bl_target(const struct iboot64_img* img, size_t p) {
	if(!is_bl(img, p))
		return SIZE_MAX;
	uint16_t h = rd16(img, p), l = rd16(img, p + 2);
	unsigned sign = (h >> 10) & 1;
	uint32_t bits = sign << 24 | (((l >> 13) & 1) ^ sign ^ 1) << 23 |
		(((l >> 11) & 1) ^ sign ^ 1) << 22 |
		(h & 0x3ff) << 12 | (l & 0x7ff) << 1;
	int32_t displacement = (int32_t)(bits << 7) >> 7;
	int64_t target = (int64_t)p + 4 + displacement;
	return target >= 0 && target < (int64_t)img->len ? (size_t)target : SIZE_MAX;
}

// Reuse the watchOS 7.4+ boot-args builder for the custom string.
static int split_bootargs_patch(struct iboot64_img* img, const char* args) {
	size_t rd = find_string(img, "rd=md0"), progress = find_string(img, " -progress"),
		restore = find_string(img, " -restore"), lit, unused;
	unsigned reg;
	size_t x = ref(img, rd, 0, &reg, &lit);
	if(x == SIZE_MAX || x < 4 || x + 58 > img->len || reg != 0 ||
		(rd16(img, x) & 0xff00) != 0x4800 ||
		ref(img, rd, x + 2, &reg, &unused) != SIZE_MAX)
		return -1;
	unsigned dst = (rd16(img, x + 38) >> 8) & 7;
	if(rd16(img, x - 4) != 0x2800 || (rd16(img, x - 2) & 0xff00) != 0xd000 ||
		rd16(img, x + 2) != 0x2120 || rd16(img, x + 4) != 0x9000 ||
		(rd16(img, x + 6) & 0xff00) != 0xa800 || rd16(img, x + 8) != 0x2200 ||
		rd16(img, x + 10) != 0x2320 || !is_bl(img, x + 12) ||
		!is_bl(img, x + 16) || rd16(img, x + 20) != 0xb128 ||
		rd16(img, x + 22) != rd16(img, x + 6) ||
		rd16(img, x + 26) != 0x2220 || rd16(img, x + 28) != 0x2320 ||
		!is_bl(img, x + 30) || !is_bl(img, x + 34) ||
		(rd16(img, x + 38) & 0xf8ff) != (0xa800 | (rd16(img, x + 6) & 0xff)) ||
		rd16(img, x + 40) != 0x07c0 || (rd16(img, x + 42) & 0xff00) != 0xd100 ||
		rd16(img, x + 46) != (0x4600 | dst << 3) ||
		rd16(img, x + 48) != 0x2220 || rd16(img, x + 50) != 0x2320 ||
		!is_bl(img, x + 52) || (rd16(img, x + 56) & 0xf800) != 0xe000)
		return -1;
	size_t append = bl_target(img, x + 30);
	if(append == SIZE_MAX || append != bl_target(img, x + 52) ||
		bl_target(img, x + 12) == SIZE_MAX || append == bl_target(img, x + 12) ||
		bl_target(img, x + 16) == SIZE_MAX || bl_target(img, x + 34) == SIZE_MAX)
		return -1;

	int32_t disp = rd16(img, x + 56) & 0x7ff;
	if(disp & 0x400)
		disp -= 0x800;
	int64_t join_signed = (int64_t)x + 60 + disp * 2;
	if(join_signed < (int64_t)x + 60 || join_signed + 4 > (int64_t)img->len ||
		join_signed > (int64_t)x + 512)
		return -1;
	size_t join = (size_t)join_signed;
	if((int64_t)x + 2 + (int8_t)(rd16(img, x - 2) & 0xff) * 2 != (int64_t)join - 2 ||
		(int64_t)x + 46 + (int8_t)(rd16(img, x + 42) & 0xff) * 2 != (int64_t)join)
		return -1;
	size_t suffix = literal(img, x + 24, &reg);
	if(suffix == SIZE_MAX || reg != 1 || progress == SIZE_MAX ||
		rd32(img, suffix) != img->base + progress)
		return -1;
	suffix = literal(img, x + 44, &reg);
	if(suffix == SIZE_MAX || reg != 1 || restore == SIZE_MAX ||
		rd32(img, suffix) != img->base + restore)
		return -1;
	size_t fallback = literal(img, join - 2, &reg);
	if(fallback == SIZE_MAX || reg != dst ||
		(rd16(img, join - 2) & 0xf800) != 0x4800)
		return -1;
	uint32_t empty = rd32(img, fallback);
	if(empty < img->base || empty - img->base >= img->len ||
		((const uint8_t *)img->buf)[empty - img->base] || fallback == lit ||
		(lit >= x && lit < x + 58) || (fallback >= x && fallback < x + 58))
		return -1;
	size_t entry = x, dest = x + 4, capacity = 53, n = strlen(args);
	uint16_t global_load = 0, global_store = 0;
	uint16_t args_load = (rd16(img, x) & 0xf8ff) | dst << 8;
	if(n > capacity && x >= 26) {
		// Reuse the stack-string setup too, leaving 75 bytes plus NUL.
		size_t start = x - 26;
		unsigned stack_string = (rd16(img, x + 6) & 255);
		int valid = stack_string <= 248 && rd16(img, x - 6) == 0x6800;
		for(unsigned i = 0; valid && i < 8; i++)
			valid = rd16(img, start + i * 2) ==
				(0x9000 | dst << 8 | (stack_string + 7 - i));
		unsigned global_reg;
		size_t global = literal(img, x - 10, &global_reg);
		size_t global_pc = (start + 4) & ~(size_t)3;
		size_t args_pc = (start + 8) & ~(size_t)3;
		uint32_t global_address = global == SIZE_MAX ? 0 : rd32(img, global);
		if(valid && global != SIZE_MAX && global_reg == 0 &&
			(rd16(img, x - 10) & 0xff00) == 0x4800 &&
			rd16(img, x - 8) == 0x900e && img->len >= 0x340 &&
			!(global_address & 3) && global_address >= img->base + img->len &&
			(uint64_t)global_address + 4 <= rd32(img, 0x33c) &&
			global >= global_pc && global - global_pc <= 1020 &&
			lit >= args_pc && lit - args_pc <= 1020 &&
			!(global >= start && global < x + 58) &&
			!(lit >= start && lit < x + 58) &&
			!(fallback >= start && fallback < x + 58)) {
			global_load = 0x4800 | ((global - global_pc) / 4);
			global_store = rd16(img, x - 8);
			args_load = 0x4800 | dst << 8 | ((lit - args_pc) / 4);
			entry = start;
			dest = start + 8;
			capacity = 75;
		}
	}
	if(n > capacity) {
		WARN("This Thumb image has room for at most %zu boot-argument bytes\n", capacity);
		return -1;
	}
	if(entry != x) {
		wr16(img, entry, global_load);
		wr16(img, entry + 2, global_store);
		wr16(img, entry + 4, args_load);
		wr16(img, entry + 6, 0xe000 | ((join - entry - 10) / 2));
	} else {
		// LDR selected, [original literal]; B join.
		wr16(img, entry, args_load);
		wr16(img, entry + 2, 0xe000 | ((join - entry - 6) / 2));
	}
	memset((uint8_t *)img->buf + dest, 0, capacity + 1);
	memcpy((uint8_t *)img->buf + dest, args, n);
	wr32(img, lit, (uint32_t)(img->base + dest));
	wr32(img, fallback, (uint32_t)(img->base + dest));
	LOG("Set split Thumb boot arguments at 0x%zx (join 0x%zx, literals 0x%zx/0x%zx)\n",
		dest, join, lit, fallback);
	return 0;
}

// Patch kernel handoff arguments because bootx skips the upgrade command's builder.
static int kernel_bootargs_patch(struct iboot64_img* img, const char* args,
	size_t dest, size_t capacity) {
	size_t format = find_string(img, "%s force-usb-power=1 ");
	size_t plain = find_string(img, "%s "), bootargs = find_string(img, "boot-args");
	if(format == SIZE_MAX || plain == SIZE_MAX || bootargs == SIZE_MAX || dest == SIZE_MAX)
		return -1;
	size_t selected = SIZE_MAX, selected_pool = SIZE_MAX, selected_format = SIZE_MAX;
	for(size_t q = 0x344; q + 28 <= img->len; q += 2) {
		unsigned reg, first_reg;
		size_t pool = literal(img, q, &reg), first = literal(img, q - 2, &first_reg);
		if(pool == SIZE_MAX || first == SIZE_MAX || reg != first_reg ||
			rd32(img, pool) != img->base + format || rd32(img, first) != img->base + plain ||
			(rd16(img, q - 4) != 0xbf0c && rd16(img, q - 4) != 0xbf14))
			continue;
		for(size_t x = q > 0x3a0 ? q - 96 : 0x340; x + 8 <= q; x += 2) {
			uint16_t load = rd16(img, x), cmp = rd16(img, x + 2), mov = rd16(img, x + 6);
			unsigned dst = (load >> 8) & 7, src = (cmp >> 8) & 7, unused;
			size_t empty = literal(img, x, &unused);
			if((load & 0xf800) != 0x4800 || (cmp & 0xf8ff) != 0x2800 ||
				rd16(img, x + 4) != 0xbf18 || mov != (0x4600 | src << 3 | dst) ||
				empty == SIZE_MAX || rd32(img, empty) < img->base ||
				rd32(img, empty) - img->base >= img->len ||
				((const uint8_t *)img->buf)[rd32(img, empty) - img->base])
				continue;
			int compact = reg == 2 && rd32(img, q + 2) == 0x0048f106 &&
				rd32(img, q + 6) == 0x7180f44f && rd16(img, q + 10) == (0x4603 | dst << 3) &&
				(is_bl(img, q + 12) || (rd16(img, q + 12) == 0x4635 && is_bl(img, q + 14)));
			int stacked = reg == 0 && rd32(img, q + 2) == 0x7180f44f &&
				rd16(img, q + 6) == 0x2200 && rd16(img, q + 8) == 0xe88d &&
				rd16(img, q + 10) == (1u | 1u << dst) && rd32(img, q + 12) == 0x0038f106 &&
				rd32(img, q + 16) == 0x7382f44f && is_bl(img, q + 20);
			int paired = reg == 0 && rd16(img, q + 2) == 0x2200 &&
				rd32(img, q + 4) == 0x7380f44f && rd16(img, q + 8) == 0xe9cd &&
				rd16(img, q + 10) == dst << 8 && (rd16(img, q + 12) & 0xff00) == 0x9900 &&
				rd32(img, q + 14) == 0x0038f101 && rd16(img, q + 18) == 0x460d &&
				rd32(img, q + 20) == 0x7180f44f && is_bl(img, q + 24);
			if(!compact && !stacked && !paired)
				continue;
			if(x < 0x380)
				continue;
			size_t call = src == 0 ? x - 4 : x - 16;
			if(!is_bl(img, call) || (src != 0 && rd16(img, x - 12) != (0x4600 | src)))
				continue;
			int lookup = 0;
			for(size_t p = x - 64; p < call; p += 2) {
				size_t l = literal(img, p, &unused);
				if(l != SIZE_MAX && unused == 0 && rd32(img, l) == img->base + bootargs)
					lookup = 1;
			}
			if(!lookup)
				continue;
			if(selected != SIZE_MAX)
				return -1;
			selected = x;
			selected_pool = empty;
			selected_format = q;
		}
	}
	if(selected == SIZE_MAX || strlen(args) > capacity)
		return -1;
	memcpy((uint8_t *)img->buf + dest, args, strlen(args) + 1);
	wr32(img, selected_pool, (uint32_t)(img->base + dest));
	wr16(img, selected + 4, 0xbf00);
	wr16(img, selected + 6, 0xbf00);
	LOG("Set kernel Thumb boot arguments at 0x%zx (selector 0x%zx, literal 0x%zx, formatter 0x%zx)\n",
		dest, selected, selected_pool, selected_format);
	return 0;
}

int watch_bootargs_patch(struct iboot64_img* img, const char* args) {
	// Unified loaders without certificate text can reuse a fatal diagnostic string.
	static const char diagnostic[] = "%s:%d assert failed:seems like nand might not have enough space to accomodate exported capacity \n";
	static const char storage[] = "Reliance on this certificate by any party assumes acceptance of "
		"the then applicable standard terms and conditions of use, "
		"certificate policy and certification practice statements.";
	size_t dest = SIZE_MAX, n = strlen(args);
	size_t capacity = sizeof(storage) - 2;
	if(n >= sizeof(storage) - 1) {
		WARN("Thumb boot arguments must be at most %zu bytes\n", sizeof(storage) - 2);
		return -1;
	}
	const uint8_t* b = img->buf;
	for(size_t p = 0; p + sizeof(storage) - 1 <= img->len; p++)
		if(!memcmp(b + p, storage, sizeof(storage) - 1)) {
			dest = p;
			break;
		}
	if(dest == SIZE_MAX && n < sizeof(diagnostic)) {
		dest = find_string(img, diagnostic);
		if(dest != SIZE_MAX)
			capacity = sizeof(diagnostic) - 1;
	}
	if(find_string(img, " rd=md0") != SIZE_MAX ||
		find_string(img, " rd=md0 nand-enable-reformat=1 -progress") != SIZE_MAX)
		return kernel_bootargs_patch(img, args, dest, capacity);
	size_t argstr = find_string(img, DEFAULT_BOOTARGS_STRING);
	if(argstr == SIZE_MAX)
		argstr = find_string(img, "rd=md0 nand-enable-reformat=1 -progress -restore");
	if(argstr == SIZE_MAX)
		argstr = find_string(img, OTHER_DEFAULT_BOOTARGS_STRING);
	if(argstr == SIZE_MAX)
		return split_bootargs_patch(img, args);

	if(dest == SIZE_MAX) {
		size_t capacity = strlen((const char *)b + argstr);
		if(n > capacity) {
			WARN("This Thumb image has room for at most %zu boot-argument bytes\n", capacity);
			return -1;
		}
		dest = argstr;
	}
	if(dest == SIZE_MAX)
		return -1;
	size_t lit, x;
	unsigned argreg;
	x = ref(img, argstr, 0, &argreg, &lit);
	if(x == SIZE_MAX)
		return -1;
	size_t it = SIZE_MAX;
	unsigned dst = 0, src = 0;
	for(size_t p = x + 2; p + 4 <= img->len && p < x + 40; p += width(rd16(img, p))) {
		uint16_t h = rd16(img, p), mov = rd16(img, p + 2);
		if((h == 0xbf08 || h == 0xbf18) && (mov & 0xff00) == 0x4600) {
			dst = (mov & 7) | ((mov >> 4) & 8);
			src = (mov >> 3) & 15;
			if(src == argreg || dst == argreg) {
				it = p;
				break;
			}
		}
	}
	if(it == SIZE_MAX || dst > 7)
		return -1;
	// Find the empty default used without a ramdisk.
	size_t fallback = SIZE_MAX;
	for(size_t p = it + 4; p + 4 <= img->len && p < it + 128; p += 2) {
		unsigned r;
		size_t l = literal(img, p, &r);
		if(l == SIZE_MAX || r != dst)
			continue;
		uint32_t ptr = rd32(img, l);
		if(ptr < img->base || ptr - img->base >= img->len)
			continue;
		if(b[ptr - img->base] == 0) {
			fallback = l;
			break;
		}
	}
	if(fallback == SIZE_MAX && dst == argreg)
		return -1;
	memcpy((uint8_t *)img->buf + dest, args, n + 1);
	wr32(img, lit, (uint32_t)(img->base + dest));
	wr16(img, it, 0xbf00); // nop
	if(dst == argreg)
		wr16(img, it + 2, 0xbf00);
	if(fallback != SIZE_MAX)
		wr32(img, fallback, (uint32_t)(img->base + dest));
	LOG("Set Thumb boot arguments at 0x%zx (xref 0x%zx, selector 0x%zx, literal 0x%zx, fallback 0x%zx)\n",
		dest, x, it, lit, fallback);
	return 0;
}

int watch_command_patch(struct iboot64_img* img, const char* command, uint64_t target) {
	if(target > UINT32_MAX || !target || !*command)
		return -1;

	target |= 1;
	size_t n = strlen(command) + 1, handler = SIZE_MAX;
	const uint8_t* b = img->buf;
	for(size_t s = 1; n <= img->len && s <= img->len - n; s++) {
		if(b[s - 1] || memcmp(b + s, command, n))
			continue;
		for(size_t p = 0; p + 12 <= img->len; p += 4) {
			if(rd32(img, p) != img->base + s)
				continue;
			uint32_t old = rd32(img, p + 4), desc = rd32(img, p + 8);
			if(!(old & 1) || (old & ~1U) < img->base || (old & ~1U) - img->base >= img->len ||
				desc < img->base || desc - img->base >= img->len)
				continue;
			if(handler != SIZE_MAX)
				return -1;
			handler = p + 4;
		}
	}
	if(handler == SIZE_MAX)
		return -1;
	wr32(img, handler, (uint32_t)target);
	LOG("Set Thumb command %s handler to 0x%08x\n", command, (unsigned)target);
	return 0;
}

static size_t command_handler(const struct iboot64_img* img, const char* command) {
	size_t text = find_string(img, command), selected = SIZE_MAX;
	if(text == SIZE_MAX)
		return SIZE_MAX;
	for(size_t p = 0; p + 12 <= img->len; p += 4) {
		if(rd32(img, p) != img->base + text)
			continue;
		uint32_t handler = rd32(img, p + 4), description = rd32(img, p + 8);
		if(!(handler & 1) || (handler & ~1U) < img->base ||
			(handler & ~1U) - img->base >= img->len || description < img->base ||
			description - img->base >= img->len)
			continue;
		if(selected != SIZE_MAX)
			return SIZE_MAX;
		selected = (handler & ~1U) - img->base;
	}
	return selected;
}

// Development consoles may enforce only the com.apple.System namespace guard.
static int unrestricted_setenv(const struct iboot64_img* img, size_t namespace_check) {
	size_t handler = command_handler(img, "setenv");
	if(handler == SIZE_MAX)
		return 0;
	size_t end = handler + 0x180;
	if(end < handler || end > img->len)
		end = img->len;
	int namespace_seen = 0;
	for(size_t p = handler; p + 4 <= end; p += 2) {
		if(!is_bl(img, p))
			continue;
		size_t target = bl_target(img, p);
		if(target == namespace_check) {
			namespace_seen = 1;
			continue;
		}
		if(namespace_seen && p >= 2 && rd16(img, p - 2) == 0x2101 &&
			target != SIZE_MAX && target + 4 <= img->len &&
			rd16(img, target) == 0x2000 && rd16(img, target + 2) == 0x4770)
			return 1;
	}
	return 0;
}

/* Literal pool data can decode as a load, so skip references outside functions. */
static size_t function_ref(const struct iboot64_img* img, size_t target, unsigned* reg,
	size_t* function) {
	size_t l;
	for(size_t x = ref(img, target, 0, reg, &l); x != SIZE_MAX; x = ref(img, target, x + 2, reg, &l)) {
		*function = function_start(img, x);
		if(*function != SIZE_MAX)
			return x;
	}
	return SIZE_MAX;
}

int watch_nvram_patch(struct iboot64_img* img) {
	size_t str = find_string(img, "debug-uarts");
	if(str == SIZE_MAX)
		return -1;
	size_t funcs[3], count = 0;
	int legacy_shared_list = 0, shared_policy_list = 0;

	for(size_t p = 4; p + 4 <= img->len; p += 4) {
		if(rd32(img, p) != img->base + str)
			continue;
		size_t start = p, entries = 0;
		while(start >= 4 && rd32(img, start - 4) && entries++ < 64) {
			uint32_t ptr = rd32(img, start - 4);
			if(ptr < img->base || ptr - img->base >= img->len)
				break;
			start -= 4;
		}
		if(start < 4 || rd32(img, start - 4) || count >= 2)
			continue;
		unsigned reg;
		size_t l, f, x = ref(img, start, 0, &reg, &l);
		if(x == SIZE_MAX)
			continue;
		if(function_ref(img, start, &reg, &f) == SIZE_MAX)
			return -1;
		if(count && funcs[0] == f)
			continue;
		funcs[count++] = f;
		// watchOS 1 shares one list for setenv and persistence.
		static const char* const legacy[] = {"auto-boot", "boot-args", "debug-uarts", "filesize"};
		int matches = start + 20 <= img->len && rd32(img, start + 16) == 0;
		for(size_t j = 0; matches && j < 4; j++) {
			size_t text = find_string(img, legacy[j]);
			if(text == SIZE_MAX || rd32(img, start + j * 4) != img->base + text)
				matches = 0;
		}
		legacy_shared_list |= matches;
		static const char* const policy[] = {
			"boot-args", "com.apple.System.boot-nonce", "debug-uarts"
		};
		unsigned found = 0;
		for(size_t q = start; q + 4 <= img->len && q < start + 256; q += 4) {
			uint32_t value = rd32(img, q);
			if(!value)
				break;
			for(size_t j = 0; j < sizeof(policy) / sizeof(policy[0]); j++) {
				size_t text = find_string(img, policy[j]);
				if(text != SIZE_MAX && value == img->base + text)
					found |= 1u << j;
			}
		}
		shared_policy_list |= found == (1u << (sizeof(policy) / sizeof(policy[0]))) - 1;
	}
	size_t system = find_string(img, "com.apple.System."), namespace_check;
	unsigned reg;
	size_t x = function_ref(img, system, &reg, &namespace_check);
	if(x == SIZE_MAX || reg != 1 || x + 4 > img->len || rd16(img, x + 2) != 0x2211)
		return -1;
	int namespace_only = count == 0 && unrestricted_setenv(img, namespace_check);
	if(count != 2 && !(count == 1 && (legacy_shared_list || shared_policy_list)) &&
		!namespace_only)
		return -1;
	funcs[count++] = namespace_check;
	for(size_t i = 0; i < count; i++) {
		wr16(img, funcs[i], 0x2000); // movs r0, #0; bx lr
		wr16(img, funcs[i] + 2, 0x4770);
		LOG("Unlocked Thumb NVRAM check at 0x%zx\n", funcs[i]);
	}
	return 0;
}

/* iPhone ARM32 consoles inline the namespace check in getenv/setenv. */
static int arm32_nvram_string_pointer(const struct iboot64_img* img, size_t p) {
    if(p + 4 > img->len) return 0;
    uint32_t ptr = rd32(img, p);
    if(ptr < img->base || ptr - img->base >= img->len) return 0;
    const uint8_t* b = img->buf;
    size_t off = ptr - img->base;
    for(size_t n = 0; n < 128 && off + n < img->len; n++) {
        if(!b[off + n]) return n != 0;
        if(b[off + n] <= 32 || b[off + n] >= 127) return 0;
    }
    return 0;
}

int arm32_nvram_patch(struct iboot64_img* img) {
    size_t reader = command_handler(img, "getenv");
    if(reader == SIZE_MAX) reader = command_handler(img, "printenv");
    size_t handlers[4] = { reader, command_handler(img, "setenv"),
                           command_handler(img, "saveenv"), command_handler(img, "printenv") };
    if(handlers[0] == SIZE_MAX || handlers[1] == SIZE_MAX || handlers[2] == SIZE_MAX) {
        if(find_string(img, "com.apple.System.") == SIZE_MAX &&
           find_string(img, "setenv") == SIZE_MAX && find_string(img, "saveenv") == SIZE_MAX) {
            LOG("ARM32 loader has no NVRAM recovery commands, unlock not applicable\n");
            return 0;
        }
        return -1;
    }
    size_t namespace_calls[8], namespace_count = 0, funcs[4], count = 0;
    size_t system = find_string(img, "com.apple.System.");
    /* 2.0 LLBs place clearenv directly after printenv. */
    size_t clearenv = command_handler(img, "clearenv");
    for(size_t h = 0; h < 4; h++) {
        if(h == 2 || handlers[h] == SIZE_MAX || (h == 3 && handlers[h] == reader)) continue;
        size_t start = handlers[h], end = start + 0x300;
        if(end > img->len) end = img->len;
        for(size_t j = 0; j < 4; j++)
            if(handlers[j] > start && handlers[j] < end) end = handlers[j];
        if(clearenv != SIZE_MAX && clearenv > start && clearenv < end) end = clearenv;
        size_t before = namespace_count;
        for(size_t p = start; p + 4 <= end; p += width(rd16(img, p))) {
            unsigned reg;
            size_t slot = literal(img, p, &reg);
            if(system == SIZE_MAX || slot == SIZE_MAX || reg != 1 || rd32(img, slot) != img->base + system) continue;
            int length = 0;
            size_t call = SIZE_MAX;
            for(size_t q = p > start + 4 ? p - 4 : start; q + 4 <= end && q <= p + 16; q += width(rd16(img, q))) {
                if(rd16(img, q) == 0x2211) length = 1;
                if(q > p && is_bl(img, q)) { call = q; break; }
            }
            int compare = 0, reject = 0;
            if(call != SIZE_MAX) for(size_t q = call + 4; q + 2 <= end && q <= call + 20; q += width(rd16(img, q))) {
                uint16_t w = rd16(img, q);
                if((w & 0xf8ff) == 0x2800) compare = 1;
                if(compare && (w & 0xfe00) == 0xd000) reject = 1;
                if((w & 0xfd00) == 0xb100 && !(w & 0x800)) reject = 1;
            }
            if(!length || !reject || call == SIZE_MAX || namespace_count == 8) return -1;
            namespace_calls[namespace_count++] = call;
        }
        if(namespace_count - before > (h == 1 ? 1u : 2u)) return -1;
    }
    if(system != SIZE_MAX && namespace_count == 0) {
        size_t pos = 0;
        for(;;) {
            size_t slot;unsigned reg;
            size_t x = ref(img, system, pos, &reg, &slot);
            if(x == SIZE_MAX) break;
            pos = x + 2;
            size_t f = function_start(img, x);
            /* Shared helper computes strcmp(...) == 0 as a boolean. */
            static const uint16_t tails[][5] = {
                {0x1c03,0x3801,0x4398,0x0fc0,0xbd80},
                {0xf1d0,0x0001,0xbf38,0x2000,0xbd80},
            };
            if(reg != 1 || f == SIZE_MAX || x != f + 4 || rd16(img, x + 2) != 0x2211 ||
               !is_bl(img, x + 4) || x + 18 > img->len) continue;
            int valid = 0;
            for(size_t variant = 0; variant < sizeof(tails)/sizeof(tails[0]); variant++) {
                int match = 1;
                for(size_t j = 0; j < sizeof(tails[0])/sizeof(tails[0][0]); j++)
                    if(rd16(img, x + 8 + j*2) != tails[variant][j]) match = 0;
                valid |= match;
            }
            unsigned callers = 0;
            for(size_t h = 0; h < 2; h++) {
                size_t end = handlers[h] + 0x180;
                if(end > img->len) end = img->len;
                for(size_t q = handlers[h]; q + 4 <= end; q += width(rd16(img, q)))
                    if(bl_target(img, q) == f) callers |= 1u << h;
            }
            if(!valid || callers != 3 || count) return -1;
            funcs[count++] = f;
        }
        if(!count) return -1;
    } else if(system != SIZE_MAX && namespace_count < 2) return -1;
    size_t debug = find_string(img, "debug-uarts");
    for(size_t p = 0; debug != SIZE_MAX && p + 4 <= img->len; p += 4) {
        if(rd32(img, p) != img->base + debug) continue;
        size_t start = p, end = p;
        while(start >= 4 && p - start < 256 && arm32_nvram_string_pointer(img, start - 4)) start -= 4;
        unsigned entries = 0;
        int bootargs = 0;
        end = start;
        while(end + 4 <= img->len && end - start < 256 && arm32_nvram_string_pointer(img, end)) {
            size_t s = rd32(img, end) - img->base;
            bootargs |= !strcmp((const char*)img->buf + s, "boot-args");
            end += 4; entries++;
        }
        if(!bootargs || entries < 3 || end + 4 > img->len || rd32(img, end)) continue;
        size_t pos = 0, owners = 0;
        for(;;) {
            size_t slot; unsigned reg;
            size_t x = ref(img, start, pos, &reg, &slot);
            if(x == SIZE_MAX) break;
            pos = x + 2;
            size_t f = function_start(img, x);
            if(f == SIZE_MAX) continue;
            owners++;
            int duplicate = 0;
            for(size_t j = 0; j < count; j++) duplicate |= funcs[j] == f;
            if(duplicate) continue;
            if(count == 4) return -1;
            funcs[count++] = f;
        }
        if(!owners) return -1;
    }
    if(!namespace_count && !count) {
        if(img->VERS >= 900) return -1;
        LOG("ARM32 console has no protected NVRAM policy, unlock not applicable\n");
        return 0;
    }
    for(size_t j = 0; j < namespace_count; j++) {
        wr16(img, namespace_calls[j], 0x2001);
        wr16(img, namespace_calls[j] + 2, 0x2001);
        LOG("Unlocked ARM32 NVRAM namespace call at 0x%zx\n", namespace_calls[j]);
    }
    for(size_t j = 0; j < count; j++) {
        wr16(img, funcs[j], 0x2000);
        wr16(img, funcs[j] + 2, 0x4770);
        LOG("Unlocked ARM32 NVRAM policy at 0x%zx\n", funcs[j]);
    }
    return 0;
}

static size_t cb_target(const struct iboot64_img* img, size_t p) {
	uint16_t h = rd16(img, p);
	if((h & 0xf500) != 0xb100)
		return SIZE_MAX;
	return p + 4 + ((h >> 3) & 31) * 2 + ((h >> 9) & 1) * 64;
}

// Require both cache paths to use the same PMGR scratch words.
static int nonce_cache(const struct iboot64_img* img, size_t call, size_t* branch,
	uint16_t* replacement) {
	if(call < 32 || call + 32 > img->len)
		return 0;
	size_t b = call - 2, cached;
	uint16_t h = rd16(img, b);
	if(h == 0x2000) { // Newer consume_nonce(false).
		b -= 2;
		h = rd16(img, b);
	}
	if((h & 0xff00) == 0xd100 || (h & 0xff00) == 0xd400) {
		cached = b + 4 + (int8_t)(h & 255) * 2;
		*replacement = 0xbf00;
	} else {
		// watchOS 1 branches into regeneration, past the cached return.
		b = call - 12;
		h = rd16(img, b);
		if((h & 0xff00) != 0xd000 || b + 4 + (int8_t)(h & 255) * 2 != call)
			return 0;
		cached = b + 2;
		*replacement = 0xe000 | ((call - b - 4) / 2);
	}
	if(cached >= img->len || img->len - cached < 10)
		return 0;
	if((h & 0xff00) == 0xd400) {
		if(rd16(img, b - 2) != 0x0780) // LSLS r0,r0,#30 tests PMGR bit 1.
			return 0;
	} else if(rd16(img, b - 4) != 0xf010 || rd16(img, b - 2) != 0x0f02)
		return 0; // TST.W r0,#2.
	uint32_t flag, low, high, cached_low, cached_high;
	unsigned reg;
	size_t q = call + 4, pool;
	uint16_t store = rd16(img, q);
	if((store & 0xf83f) == 0x6020 && rd16(img, q + 2) == store + 0x41) {
		// Newer platforms keep all scratch words under one r4 base.
		if(rd16(img, q + 4) != 0x6822 || rd16(img, q + 6) != 0xf042 ||
			rd16(img, q + 8) != 0x0202 || rd16(img, q + 10) != 0x6022 ||
			rd16(img, q + 12) != 0xbdd0 || cached != q + 14 ||
			rd16(img, cached) != store + 0x0800 ||
			rd16(img, cached + 2) != store + 0x0841 ||
			rd16(img, cached + 4) != 0xbdd0)
			return 0;
		size_t load = (h & 0xff00) == 0xd400 ? b - 6 : b - 8;
		pool = literal(img, load, &reg);
		if(pool == SIZE_MAX || reg != 4 || rd16(img, load + 2) != 0x6820)
			return 0;
		flag = rd32(img, pool);
		low = flag + ((store >> 6) & 31) * 4;
		high = low + 4;
		cached_low = low;
		cached_high = high;
	} else {
		// Early S0 uses three individual literal addresses.
		pool = literal(img, q, &reg);
		if(pool == SIZE_MAX || reg != 2)
			return 0;
		low = rd32(img, pool);
		pool = literal(img, q + 2, &reg);
		if(pool == SIZE_MAX || reg != 3)
			return 0;
		high = rd32(img, pool);
		pool = literal(img, q + 4, &reg);
		if(pool == SIZE_MAX || reg != 4)
			return 0;
		flag = rd32(img, pool);
		if(rd16(img, q + 6) != 0x6010 || rd16(img, q + 8) != 0x6019 ||
			rd16(img, q + 10) != 0x6822 || rd16(img, q + 12) != 0xf042 ||
			rd16(img, q + 14) != 0x0202 || rd16(img, q + 16) != 0x6022 ||
			(rd16(img, q + 18) != 0xbdd0 && rd16(img, q + 18) != 0xbd90))
			return 0;
		pool = literal(img, cached, &reg);
		if(pool == SIZE_MAX || reg != 0)
			return 0;
		cached_low = rd32(img, pool);
		pool = literal(img, cached + 2, &reg);
		if(pool == SIZE_MAX || reg != 1 || rd16(img, cached + 4) != 0x6800 ||
			rd16(img, cached + 6) != 0x6809 ||
			(rd16(img, cached + 8) != 0xbdd0 && rd16(img, cached + 8) != 0xbd90))
			return 0;
		cached_high = rd32(img, pool);
		int flag_load = 0;
		for(size_t p = b - 16; p + 2 <= b - 4; p += 2) {
			pool = literal(img, p, &reg);
			if(pool != SIZE_MAX && reg == 0 && rd32(img, pool) == flag)
				flag_load++;
		}
		if(flag_load != 1 || rd16(img, b - 6) != 0x6800)
			return 0;
	}
	if((flag & 3) || low != cached_low || high != cached_high || high != low + 4 ||
		low < flag || low - flag > 0x100 || (flag >= img->base && flag - img->base < img->len))
		return 0;
	*branch = b;
	return 1;
}

int watch_freshnonce_patch(struct iboot64_img* img) {
	size_t string = find_string(img, "com.apple.System.boot-nonce"), lit;
	unsigned reg;
	size_t refs[3], count = 0, at = 0;
	while(count < 3 && (at = ref(img, string, at, &reg, &lit)) != SIZE_MAX) {
		if(reg != 0)
			return -1;
		refs[count++] = at;
		at += 2;
	}
	if(!count || count > 2)
		return -1;
	size_t reader = function_start(img, refs[0]);
	if(reader == SIZE_MAX || refs[0] - reader > 32)
		return -1;
	// A generator reader must parse exactly 18 hex characters into a uint64.
	int parser = 0;
	size_t parse = SIZE_MAX;
	for(size_t p = refs[0] + 2; p + 14 <= img->len && p < refs[0] + 48; p += 2)
		if(rd16(img, p) == 0x2812 && (rd16(img, p + 2) & 0xff00) == 0xd100 &&
			rd16(img, p + 6) == 0x2100 && rd16(img, p + 8) == 0x2210 &&
			is_bl(img, p + 10)) {
			parser++;
			parse = p;
		}
	if(parser != 1)
		return -1;
	size_t preserve = SIZE_MAX, join = SIZE_MAX;
	if(count == 2) {
		preserve = refs[1];
		if(function_start(img, preserve) != reader || preserve + 14 > img->len ||
			!is_bl(img, preserve + 2) || !is_bl(img, preserve + 8) ||
			(rd16(img, preserve + 6) & 0xfd07) != 0xb100 ||
			(rd16(img, preserve + 12) & 0xfd07) != 0xb100)
			return -1;
		join = cb_target(img, preserve + 12);
		if(join <= preserve + 14 || join > preserve + 48 || join + 2 > img->len ||
			cb_target(img, preserve + 6) >= join || bl_target(img, preserve + 2) == bl_target(img, preserve + 8))
			return -1;
		uint16_t status = rd16(img, join);
		if((status & 0xffc7) == 0x4600) {
			// watchOS 2 returns the saved parse-success flag.
			unsigned saved = (status >> 3) & 7;
			int success = 0;
			for(size_t p = parse + 14; p + 2 <= preserve; p += 2)
				if(rd16(img, p) == (0x2001 | saved << 8))
					success++;
			if(saved < 4 || saved > 6 || success != 1 || join + 10 > img->len ||
				rd16(img, join + 2) != 0xb002 || rd16(img, join + 4) != 0xf85d ||
				rd16(img, join + 6) != 0xbb04 || rd16(img, join + 8) != 0xbdf0)
				return -1;
		} else {
			// watchOS 1 saves the seed and status in the consuming reader.
			unsigned literal_reg;
			size_t success = literal(img, parse + 14, &literal_reg);
			if(success == SIZE_MAX || literal_reg != 4 || !rd32(img, success) ||
				join + 22 > img->len || (status & 0xfd07) != 0xb904 ||
				cb_target(img, join) != join + 12 || rd16(img, parse + 16) != 0x9103 ||
				rd16(img, parse + 18) != 0x9002 || rd16(img, join + 2) != 0xa802 ||
				rd16(img, join + 4) != 0x2108 || !is_bl(img, join + 6) ||
				(rd16(img, join + 10) & 0xfd07) != 0xb900 ||
				rd16(img, join + 12) != 0x9802 || rd16(img, join + 14) != 0x1f3c ||
				rd16(img, join + 16) != 0x9903 || rd16(img, join + 18) != 0x46a5 ||
				rd16(img, join + 20) != 0xbd90)
				return -1;
		}
	} else {
		// The non-consuming reader ends directly after its parse/error paths.
		size_t end = refs[0];
		unsigned calls = 0;
		for(; end + 4 <= img->len && end < refs[0] + 96; end += width(rd16(img, end))) {
			uint16_t h = rd16(img, end);
			if(is_bl(img, end) || ((h & 0xf800) == 0xf000 && (rd16(img, end + 2) & 0xd001) == 0xc000))
				calls++;
			if(h == 0xbdf0)
				break;
		}
		if(end >= refs[0] + 96 || end + 4 > img->len || calls != 4)
			return -1;
	}
	size_t branch = SIZE_MAX, consume = SIZE_MAX, call = SIZE_MAX;
	uint16_t replacement = 0;
	unsigned candidates = 0;
	for(size_t p = 0x340; p + 4 <= img->len; p += 2) {
		if(bl_target(img, p) != reader)
			continue;
		size_t b;
		uint16_t value;
		if(nonce_cache(img, p, &b, &value)) {
			branch = b; replacement = value; consume = reader; call = p; candidates++;
			continue;
		}
		size_t function = function_start(img, p);
		if(function == SIZE_MAX || function == reader)
			continue;
		for(size_t q = 0x340; q + 4 <= img->len; q += 2)
			if(bl_target(img, q) == function && nonce_cache(img, q, &b, &value)) {
				branch = b; replacement = value; consume = function; call = q; candidates++;
			}
	}
	if(candidates != 1)
		return -1;
	if(preserve != SIZE_MAX) {
		wr16(img, preserve, 0xe000 | ((join - preserve - 4) / 2));
		LOG("Preserved Thumb nonce generator at 0x%zx (join 0x%zx)\n", preserve, join);
	}
	wr16(img, branch, replacement);
	LOG("Regenerated Thumb nonce at 0x%zx (reader 0x%zx, consume 0x%zx, call 0x%zx)\n",
		branch, reader, consume, call);
	return 0;
}
