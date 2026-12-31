/*
 * main.c - main file for using kairos, used to patch unpacked IM4P iOS bootloader images
 *
 * Copyright 2020 dayt0n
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

#include "newpatch.h"
#include "watchoptions.h"
#include "watchpatch.h"
#include <errno.h>
#include <inttypes.h>
#include "arm32.h"
#include "imageio.h"
#include "dfuuart.h"
#include "kaslr64.h"
#include "watchkaslr.h"

int main(int argc, char* argv[]) {
	if(argc >= 3 && kairos_arm32_probe(argv[1]))
		return kairos_arm32_main(argc, argv);
	if(argc < 3) {
		printf("Incorrect usage\nusage: %s [deciBoot] [patchediBoot] [OPTIONS]\n",argv[0]);
		printf("Options:\n\t-b [args]\t\tset boot-args\n");
		printf("\t-r, --rsa\t\tremove RSA signature checks\n");
		printf("\t-d, --debug\t\tenable kernel debug (kernel-loading images)\n");
		printf("\t--early-uart\t\t\tenable early DFU UART\n");
		printf("\t--disable-kaslr\t\tdisable kernel address randomization (iOS 6+)\n");
		printf("\t--storage-keys\t\tlegacy ARM64 UID/AES storage access\n");
		printf("\t--sepless-boot\t\tallow mBoot bootx without rsepfirmware\n");
		printf("\t-a\t\t\tuse the boot-args NVRAM variable as kernel boot-args (ARM32 iBoot)\n");
		printf("\t\t\t\tcannot be combined with -b\n");
		printf("\t--local-boot\t\tforce local boot (ARM32, ARM64)\n");
		printf("\t--remote-boot\t\tforce remote boot (ARM32, ARM64)\n");
		printf("ARM32 options: --ticket\n");
		printf("\t--boot-partition --boot-ramdisk --setenv\n");
		printf("\t--keep-env-partition\tkeep the NVRAM boot-partition over the default\n");
		printf("\t--433 --dualboot\n");
		printf("\t--retag <old> <new>\tload the new img3 type in place of old\n");
		printf("\t--img3-constraints\tskip the img3 constraint tag checks (SDOM, PROD, CHIP, ECID, ...)\n");
		printf("\t--kernelcache <name>\tload com.apple.kernelcaches/<name> (up to 11 characters)\n");
		printf("\t--keep-epoch-16\t\tkeep a fused security epoch of 16 instead of raising it to 17 (iOS 4.3.x)\n");
		printf("\t--nand-chips\t\tadd later NAND chips (iPhone 4, iPod touch 4 iOS 3.x/4.x iBoot/iBEC/iBSS,\n");
		printf("\t\t\t\tiPad 2 (iPad2,1-2,3) iOS 4.3.x/5.0.x iBoot/iBEC)\n");
		printf("\t--ppn-pools\t\tsingle-CE FMI and pool partitions (iPhone 4S iOS 5 iBoot/iBEC),\n");
		printf("\t\t\t\tcannot be combined with --433\n");
		printf("\t-c [cmd] [location]\trelocate command handler\n");
		printf("\t-n\t\t\tunlock nvram\n");
		printf("\t-f, --fresh-nonce\tbypass cached nonce (requires a saved boot-nonce generator)\n");
		printf("\t--fresh-nonce-only\tadd only the nonce patch to an already patched image\n");
		printf("\nExample usage:\n%s iBEC.dec iBEC.patched -r -d -n -b \"-v debug=0x09\" -c \"go\" 0x830000300\n",argv[0]);
		return -1;
	}
	
	char* inFile = argv[1];
	char* outFile = argv[2];
	char* bootArgs = NULL;
	char* command_str = NULL;
	uint64_t command_ptr = 0;
	struct iboot64_img iboot_in;
	int ret = 0;
	memset(&iboot_in, 0, sizeof(iboot_in));
	bool doNvramUnlock = false;
	bool doFreshNonce = false;
	bool freshNonceOnly = false;
	bool doUart = false;
	bool doKaslr = false;
	bool doDebug = false;
	bool doRsa = false;
	bool doStorageKeys = false;
	bool doSeplessBoot = false;
	bool doLocalBoot = false;
	bool doRemoteBoot = false;

	for(int i = 3; i < argc; i++) {
		if(!strcmp(argv[i], "-b") && i + 1 < argc) {
			bootArgs = argv[++i];
		} else if(!strcmp(argv[i], "-c") && i + 2 < argc) {
			command_str = argv[++i];
			char* end;
			const char* address = argv[++i];
			errno = 0;
			command_ptr = strtoull(address, &end, 0);
			if(errno || end == address || *end || address[0] < '0' || address[0] > '9' || !command_ptr) {
				WARN("Invalid command handler address: %s\n", address);
				return 1;
			}
		} else if(!strcmp(argv[i], "-r") || !strcmp(argv[i], "--rsa")) {
			doRsa = true;
		} else if(!strcmp(argv[i], "-d") || !strcmp(argv[i], "--debug")) {
			doDebug = true;
		} else if(!strcmp(argv[i], "--early-uart")) {
			doUart = true;
		} else if(!strcmp(argv[i], "--disable-kaslr")) {
			doKaslr = true;
		} else if(!strcmp(argv[i], "--storage-keys")) {
			doStorageKeys = true;
		} else if(!strcmp(argv[i], "--sepless-boot")) {
			doSeplessBoot = true;
		} else if(!strcmp(argv[i], "--local-boot")) {
			doLocalBoot = true;
		} else if(!strcmp(argv[i], "--remote-boot")) {
			doRemoteBoot = true;
		} else if(!strcmp(argv[i], "-n")) {
			doNvramUnlock = true;
		} else if(!strcmp(argv[i], "-f") || !strcmp(argv[i], "--fresh-nonce")) {
			doFreshNonce = true;
		} else if(!strcmp(argv[i], "--fresh-nonce-only")) {
			doFreshNonce = true;
			freshNonceOnly = true;
		} else {
			WARN("Unknown option or missing argument: %s\n", argv[i]);
			return 1;
		}
	}
	if(command_str && !*command_str) {
		WARN("Command name cannot be empty\n");
		return 1;
	}
	if(freshNonceOnly && (doNvramUnlock || bootArgs || command_str || doUart || doKaslr || doDebug || doRsa || doStorageKeys || doSeplessBoot ||
		doLocalBoot || doRemoteBoot)) {
		WARN("--fresh-nonce-only cannot be combined with other patch options\n");
		return 1;
	}
	if(doLocalBoot && doRemoteBoot) {
		WARN("--local-boot and --remote-boot cannot be combined\n");
		return 1;
	}
	if(kairos_check_paths(inFile, outFile))
		return 1;
	FILE* fp = fopen(inFile,"rb");
	if(!fp) {
		printf("Error opening %s for reading\n",inFile);
		return -1;
	}
	if(fseek(fp, 0, SEEK_END)) {
		fclose(fp);
		return 1;
	}
	long file_size = ftell(fp);
	if(file_size < 0x340 || fseek(fp, 0, SEEK_SET)) {
		WARN("Input is too short to be an unpacked iBoot image\n");
		fclose(fp);
		return 1;
	}
	iboot_in.len = (size_t)file_size;
	iboot_in.buf = malloc(iboot_in.len);
	if(!iboot_in.buf) {
		fclose(fp);
		return 1;
	}
	if(fread(iboot_in.buf, 1, iboot_in.len, fp) != iboot_in.len) {
		WARN("Could not read the complete input image\n");
		free(iboot_in.buf);
		fclose(fp);
		return 1;
	}
	fclose(fp);
	LOG("Patching %s\n",inFile);
	if(!memcmp(iboot_in.buf, "bvx", 3) && memchr("12-n", ((uint8_t *)iboot_in.buf)[3], 4)) {
		WARN("%s is LZFSE-compressed, kairos needs an uncompressed image\n",inFile);
		free(iboot_in.buf);
		return 1;
	}
	if(has_magic(iboot_in.buf)) {
		WARN("%s does not appear to be stripped\n",inFile);
		free(iboot_in.buf);
		return -1;
	}
	uint32_t reset;
	memcpy(&reset, iboot_in.buf, sizeof(reset));
	uint32_t base;
	if(watch_image_info(iboot_in.buf, iboot_in.len, &base)) {
		if(doStorageKeys) { WARN("Legacy ARM64 storage keys are not applicable to Thumb Watch images\n");goto patch_failed; }
		if(doLocalBoot || doRemoteBoot) { WARN("Boot mode patches are not applicable to Thumb Watch images\n");goto patch_failed; }
		if(doSeplessBoot) { WARN("--sepless-boot applies only to ARM64 mBoot images\n");goto patch_failed; }
		iboot_in.base = base;
		get_iboot64_version(&iboot_in);
		LOG("ARMv7 Thumb Watch bootloader, base 0x%08x, iBoot-%u.%u\n", base, iboot_in.VERS,
			iboot_in.minor_vers);
		if((bootArgs || doKaslr || doDebug) && !has_kernel_load_k(&iboot_in)) {
			WARN("Requested options require a kernel-loading Watch bootloader\n");
			goto patch_failed;
		}
		if((command_str || doNvramUnlock) && !has_recovery_console_k(&iboot_in)) {
			WARN("Requested options require a Watch recovery console\n");
			goto patch_failed;
		}
		if(doUart && dfu_uart_patch(iboot_in.buf, iboot_in.len))
			goto patch_failed;
		if(doFreshNonce && (!has_kernel_load_k(&iboot_in) || !has_recovery_console_k(&iboot_in))) {
			WARN("Fresh nonce patch requires a kernel-loading recovery bootloader\n");
			goto patch_failed;
		}
		if(doFreshNonce && watch_freshnonce_patch(&iboot_in) < 0) {
			WARN("Failed to patch Thumb nonce regeneration\n");
			goto patch_failed;
		}
		if(freshNonceOnly)
			goto write_output;
		if(doRsa) {
			ret = watch_sigcheck_patch(&iboot_in);
			if(ret < 0)
				goto patch_failed;
		}
		if(has_kernel_load_k(&iboot_in)) {
			if(doKaslr && watch_disable_kaslr(&iboot_in) < 0) {
				WARN("Failed to disable Watch kernel address randomization\n");
				goto patch_failed;
			}
			if(bootArgs && watch_bootargs_patch(&iboot_in, bootArgs) < 0) {
				WARN("Failed to patch Thumb boot arguments\n");
				goto patch_failed;
			}
			if(doDebug && watch_debug_patch(&iboot_in) < 0) {
				WARN("Could not enable Thumb kernel debug\n");
				goto patch_failed;
			}
		}
		if(has_recovery_console_k(&iboot_in)) {
			if(command_str && watch_command_patch(&iboot_in, command_str, command_ptr) < 0) {
				WARN("Failed to patch Thumb command handler\n");
				goto patch_failed;
			}
			if(doNvramUnlock && watch_nvram_patch(&iboot_in) < 0) {
				WARN("Failed to unlock Thumb NVRAM\n");
				goto patch_failed;
			}
		}
		goto write_output;
	}
	if(doUart && dfu_uart_patch(iboot_in.buf, iboot_in.len))
		goto patch_failed;
	if((reset & 0xff000000) == 0xea000000 ||
		!memcmp((uint8_t *)iboot_in.buf + 4, "\x18\xf0\x9f\xe5", 4) ||
		!get_iboot64_version(&iboot_in)) {
		WARN("Unsupported or invalid unpacked bootloader\n");
		goto patch_failed;
	}
	if(!get_iboot64_base_address(&iboot_in)) {
		WARN("Unsupported ARM64 bootloader base-address layout\n");
		goto patch_failed;
	}
	LOG("Base address: 0x%" PRIx64 "\n",iboot_in.base);
	if((bootArgs || doKaslr || doDebug || doSeplessBoot || doLocalBoot || doRemoteBoot) && !has_kernel_load_k(&iboot_in)) {
		WARN("Requested options require a kernel-loading ARM64 bootloader\n");
		goto patch_failed;
	}
	if((command_str || doNvramUnlock) && !has_recovery_console_k(&iboot_in)) {
		WARN("Requested options require a ARM64 recovery console\n");
		goto patch_failed;
	}
	if(doFreshNonce && (!has_kernel_load_k(&iboot_in) || !has_recovery_console_k(&iboot_in))) {
		WARN("Fresh nonce patch requires a kernel-loading recovery bootloader\n");
		goto patch_failed;
	}
	if(doFreshNonce && freshnonce_patch(&iboot_in) < 0) {
		WARN("Failed to patch ARM64 nonce regeneration\n");
		goto patch_failed;
	}
	if(freshNonceOnly)
		goto write_output;
	if(doStorageKeys && storage_keys_patch64(&iboot_in) < 0) {
		WARN("Failed to locate legacy ARM64 storage-key patches\n");goto patch_failed;
	}
	bool pac = doRsa && iboot64_pac_check(&iboot_in);
	if(has_kernel_load_k(&iboot_in)) {
		LOG("Does have kernel load\n");
		if(doKaslr && arm64_disable_kaslr(&iboot_in) < 0) {
			WARN("Failed to disable ARM64 kernel address randomization\n");
			goto patch_failed;
		}
		if(bootArgs) {
			LOG("Patching boot-args...\n");
			ret = patch_boot_args64(&iboot_in,bootArgs);
			if(ret < 0) {
				WARN("Failed to patch boot-args\n");
				goto patch_failed;
			}
		}
		if((doLocalBoot || doRemoteBoot) && boot_mode_patch64(&iboot_in, doRemoteBoot) < 0)
			goto patch_failed;
		if(doSeplessBoot && sepless_boot_patch(&iboot_in) < 0)
			goto patch_failed;
		if(doDebug) {
			LOG("Enabling kernel debug...\n");
			ret = enable_kernel_debug(&iboot_in);
			if(ret < 0) {
				WARN("Could not enable kernel debug\n");
				goto patch_failed;
			}
		}
	}
	if(has_recovery_console_k(&iboot_in)) {
		if(command_str && (command_ptr != 0)) {
			LOG("Changing command handler %s to 0x%" PRIx64 "...\n",command_str,command_ptr);
			ret = do_command_handler_patch(&iboot_in,command_str,command_ptr);
			if(ret < 0) {
				WARN("Failed to patch command handler for %s\n",command_str);
				goto patch_failed;
			}
		}
		if(doNvramUnlock) {
			LOG("Unlocking nvram...\n");
			ret = unlock_nvram(&iboot_in);
			if(ret < 0) {
				WARN("Failed to unlock nvram\n");
				goto patch_failed;
			}
		}
	}
	if(doRsa) {
		LOG("Patching out RSA signature check...\n");
		ret = rsa_sigcheck_patch(&iboot_in, pac);
		if(ret < 0)
			goto patch_failed;
	}

write_output:
	ret = kairos_write_image(inFile, outFile, iboot_in.buf, iboot_in.len);
	free(iboot_in.buf);
	if(!ret)
		LOG("Wrote patched image to %s\n",outFile);
	return ret;

patch_failed:
	WARN("Patching failed, output was not written\n");
	free(iboot_in.buf);
	return 1;
}
