/*
 * Copyright (C) 2023 Volodymyr Atamanenko
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

/**
 * @file  patch.c
 * @brief Patching some of the .so internal functions or bridging them to native
 *        for better compatibility.
 */

#include <kubridge.h>
#include <so_util/so_util.h>
#include <stdio.h>
#include <string.h>
#include <vitasdk.h>

#ifdef __cplusplus
extern "C"
{
#endif
	extern so_module so_mod;
#ifdef __cplusplus
};
#endif

#define SCE_KERNEL_MEMBLOCK_TYPE_USER_RX (0x0C20D050)

#include "utils/logger.h"
#include "utils/dialog.h"
#include "reimpl/sys.h"
#include <stdbool.h>

void __kuser_memory_barrier(void) {
	__sync_synchronize();
}

void kuser_patch(void) {
	SceKernelAllocMemBlockKernelOpt opt;
	memset(&opt, 0, sizeof(SceKernelAllocMemBlockKernelOpt));
	opt.size = sizeof(SceKernelAllocMemBlockKernelOpt);
	opt.attr = 0x1;
	opt.field_C = (SceUInt32)0x9A000000;
	if (kuKernelAllocMemBlock("atomic", SCE_KERNEL_MEMBLOCK_TYPE_USER_RX, 0x1000, &opt) < 0)
		fatal_error("Error could not allocate atomic block.");
	kuKernelMemProtect((void *)0x9A000000, (SceSize)0x1000, KU_KERNEL_PROT_EXEC | KU_KERNEL_PROT_READ | KU_KERNEL_PROT_WRITE);

	hook_addr(0x9A000FA0, (uintptr_t)__kuser_memory_barrier);
	hook_addr(0x9A000FC0, (uintptr_t)__atomic_cmpxchg);

	uint32_t patched_addr;
	for (uint32_t addr = so_mod.text_base; addr < so_mod.text_base + so_mod.text_size; addr += 4) {
		uint32_t *a = (uint32_t *)addr;
		if (*a == 0xFFFF0FC0) {
			l_debug("Patching 0x%x -> __kuser_cmpxchg", a);
			patched_addr = 0x9A000FC0;
			kuKernelCpuUnrestrictedMemcpy((void *)(addr), &patched_addr, sizeof(uint32_t));
		}
		else if (*a == 0xFFFF0FA0) {
			l_debug("Patching 0x%x -> __kuser_memory_barrier", a);
			patched_addr = 0x9A000FA0;
			kuKernelCpuUnrestrictedMemcpy((void *)(addr), &patched_addr, sizeof(uint32_t));
		}
	}
}

#include <stdlib.h>

/* ------------------------------------------------------------------ */
/* Earn to Die 2 specific patches                                      */
/* ------------------------------------------------------------------ */
#include "etd2_compat.h"

/* libc++ (NDK) std::string -> const char* */
static const char *cxx_cstr(const void *str) {
	const unsigned char *b = (const unsigned char *)str;
	if (b[0] & 1) return *(const char **)(b + 8);   /* long mode */
	return (const char *)(b + 1);                    /* short mode */
}

/* cocos2d-x only treats "/..." and "assets/..." as absolute; teach it
 * about Vita device paths so the writable (save) folder works. */
static int isAbsolutePath_hook(void *self, const void *path) {
	const char *s = cxx_cstr(path);
	if (!s) return 0;
	if (s[0] == '/') return 1;
	if (strncmp(s, "assets/", 7) == 0) return 1;
	if (strncmp(s, "ux0:", 4) == 0 || strncmp(s, "ur0:", 4) == 0 ||
	    strncmp(s, "uma0:", 5) == 0 || strncmp(s, "app0:", 5) == 0)
		return 1;
	return 0;
}

/* Intro/outro videos use an Android MediaPlayer bridge we don't have:
 * make the video system report "finished" immediately. */
static void video_construct_hook(void **out) {
	unsigned char *p = calloc(1, 0x100);
	p[0x28] = 1;
	*out = p;
	l_info("video: construct -> dummy");
}
static void video_noop(void) {}
static int video_is_stopped(void) { return 1; }
static long long video_position(void) { return 0; }
static void video_destroy(void *self) { (void)self; }

static void hook_sym(const char *sym, void *fn) {
	uintptr_t a = so_symbol(&so_mod, sym);
	if (!a) { l_error("patch: symbol not found: %s", sym); return; }
	hook_addr(a, (uintptr_t)fn);
	l_info("patch: hooked %s", sym);
}

static void etd2_patch(void) {
	etd2_compat_init();

	hook_sym("_ZNK7cocos2d16FileUtilsAndroid14isAbsolutePathERKNSt6__ndk112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEE", isAbsolutePath_hook);
	hook_sym("_ZNK7cocos2d9FileUtils14isAbsolutePathERKNSt6__ndk112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEE", isAbsolutePath_hook);

	hook_sym("_ZN5FGKit6detail9constructEPPNS0_22VideoBridgePrivateDataE", video_construct_hook);
	hook_sym("_ZN5FGKit6detail22VideoBridgePrivateDataD2Ev", video_destroy);
	hook_sym("_ZN5FGKit6detail9playVideoENS0_22VideoBridgeInitializerERKNSt6__ndk112basic_stringIcNS2_11char_traitsIcEENS2_9allocatorIcEEEE", video_noop);
	hook_sym("_ZN5FGKit6detail9isStoppedENS0_22VideoBridgeInitializerE", video_is_stopped);
	hook_sym("_ZN5FGKit6detail9stopVideoENS0_22VideoBridgeInitializerE", video_noop);
	hook_sym("_ZN5FGKit6detail17presentVideoFrameENS0_22VideoBridgeInitializerERKN7cocos2d4Mat4ERKNSt6__ndk15arrayINS2_4Vec2ELj4EEESB_", video_noop);
	hook_sym("_ZN5FGKit6detail28getVideoPositionMillisecondsENS0_22VideoBridgeInitializerE", video_position);
}

void so_patch(void) {
	kuser_patch();
	etd2_patch();
	// Sample hook with symbol name
	// hook_addr((uintptr_t)so_symbol(&so_mod, "_ZN6glitch2os7Printer5printEPKcz"), (uintptr_t)&hookedFunction);
	// Or with offset
	// hook_addr((uintptr_t)so_mod.text_base + 0xdeadbabe, (uintptr_t)&hookedFunction);
	// If you use SO_CONTINUE, define a so_hook before the function and assign to it
	// function_hook = hook_addr(...);
}