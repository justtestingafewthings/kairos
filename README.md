kairos
======
kairos is an iBoot image patcher written in C.

Supports ARM32 and ARM64 iBoot images.

Patches include:

* RSA signature check removal (`-r` / `--rsa`); on ARM64 this also lifts the 20 manifest property limit
* boot arguments (`-b` to embed them in the image)
* NVRAM boot arguments (`-a`, ARM32 iBoot): boot the kernel with the `boot-args` NVRAM variable instead of the built-in default
* kernel debug (`-d` / `--debug`)
* command handler modification (`-c`)
* kernel address randomization removal (`--disable-kaslr`, iOS 6+)
* early iBSS/LLB UART initialization (`--early-uart`, iOS 5+)
* forced local or remote boot (`--local-boot`, `--remote-boot`); before iOS 10 this forces `auto-boot` on or off
* ARM32 ticket, partition, ramdisk, environment, image retag and dualboot patches
* keep the NVRAM `boot-partition` instead of the default `boot-partition=0` (`--keep-env-partition`, ARM32)
* NVRAM unlock (`-n`)
* nonce cache bypass and generator preservation (`-f`, ARM64 and Watch)
* bootx without `rsepfirmware` (`--sepless-boot`, ARM64 mBoot)

Why?
----
I needed a C-based 64-bit iOS boot image patcher that worked with iOS 13.

Building
--------
	make

Example usage
-------------

```sh
./kairos iBEC.dec iBEC.patched -r -d -n -b "-v debug=0x09" -c "go" 0x830000300
```

Credits
-------
* [xerub](https://twitter.com/xerub), [Pwn20wnd](https://twitter.com/Pwn20wnd), [Sam Bingner](https://twitter.com/sbingner) for patchfinder64
* [tihmstar](https://twitter.com/tihmstar) for code, inspiration, and patch methods
* [Exploit3d](https://twitter.com/exploit3dguy) for code
* [iH8sn0w](https://twitter.com/iH8sn0w) for code
* [Cryptic](https://twitter.com/Cryptiiiic) for code
* [moski_dev](https://twitter.com/moski_dev) for testing, bug fixes
* [AppleDry05](https://twitter.com/AppleDry05) for testing
