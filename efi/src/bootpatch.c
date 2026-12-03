#include "u7_modules.h"
#include <intrin.h>

// 12-byte x64 absolute jump trampoline: mov rax, imm64; jmp rax
#define HOOK_SIZE 12

// Windows Vista / 7 exact 4-argument ImgArchEfiStartBootApplication ABI (RCX, RDX, R8D, R9)
typedef EFI_STATUS (EFIAPI *FN_START_BOOT_APP)(
    void* AppEntry, void* ImageBase, uint32_t ImageSize, void* ReturnArgs);
typedef EFI_STATUS (EFIAPI *FN_OSL_FWP_SETUP1)(NT_LOADER_PARAMETER_BLOCK* LoaderBlock);

static EFI_SYSTEM_TABLE* g_st = NULL;
static U7_CONFIG g_cfg;
static BOOLEAN g_in_hyperv = 0;
static BOOLEAN g_u7fb_display = 0;
static ACPI_PATCH_REPORT g_acpi_rep;

static FN_START_BOOT_APP g_orig_bootmgfw_start = NULL;
static uint8_t g_backup_bootmgfw_start[HOOK_SIZE];

static FN_START_BOOT_APP g_orig_bootmgr_start = NULL;
static uint8_t g_backup_bootmgr_start[HOOK_SIZE];

static FN_OSL_FWP_SETUP1 g_orig_osl_setup1 = NULL;
static uint8_t g_backup_osl_setup1[HOOK_SIZE];

static struct {
    BOOLEAN hook_bootmgfw_ok;
    BOOLEAN hook_bootmgr_ok;
    BOOLEAN hook_winload_ok;
    BOOLEAN osl_phase1_called;
    BOOLEAN ntos_dynpart_patched;
    BOOLEAN ntos_ibrs_patched;
    BOOLEAN ntos_crashmsr_patched;
    BOOLEAN acpi_enter_patched;
    BOOLEAN hal_warmreset_patched;
    BOOLEAN hal_poweroff_patched;
    BOOLEAN bootvid_patched;
} g_diag;

static void write_wp_mem(void* dst, const void* src, size_t len) {
    const uint64_t cr0 = __readcr0();
    const BOOLEAN wp = (cr0 & (1ULL << 16)) != 0;
    if (wp) __writecr0(cr0 & ~(1ULL << 16));
    u7_memcpy(dst, src, len);
    if (wp) __writecr0(cr0);
}

static void install_hook(void* target, void* detour, uint8_t backup[HOOK_SIZE]) {
    u7_memcpy(backup, target, HOOK_SIZE);
    uint8_t jmp[HOOK_SIZE];
    jmp[0] = 0x48;
    jmp[1] = 0xB8;
    const uint64_t addr = (uint64_t)(uintptr_t)detour;
    u7_memcpy(&jmp[2], &addr, 8);
    jmp[10] = 0xFF;
    jmp[11] = 0xE0;
    write_wp_mem(target, jmp, HOOK_SIZE);
}

static void restore_hook(void* target, const uint8_t backup[HOOK_SIZE]) {
    write_wp_mem(target, backup, HOOK_SIZE);
}

static uint32_t rd_u32(const uint8_t* p) { uint32_t v; u7_memcpy(&v, p, 4); return v; }
static int32_t  rd_i32(const uint8_t* p) { int32_t  v; u7_memcpy(&v, p, 4); return v; }
static uint16_t rd_u16(const uint8_t* p) { uint16_t v; u7_memcpy(&v, p, 2); return v; }

static BOOLEAN pe_valid_64(const uint8_t* base, size_t size, uint32_t* out_nt_off) {
    if (!base || size < 0x200) return 0;
    if (base[0] != 'M' || base[1] != 'Z') return 0;
    const uint32_t lfanew = rd_u32(base + 0x3C);
    if (lfanew + 0x108 > size) return 0;
    if (rd_u32(base + lfanew) != 0x00004550U) return 0;
    if (rd_u16(base + lfanew + 24) != 0x020BU) return 0;
    if (out_nt_off) *out_nt_off = lfanew;
    return 1;
}

static BOOLEAN pe_rva_is_discardable_init(const uint8_t* base, size_t size, uint32_t target_rva) {
    uint32_t lfanew = 0;
    if (!pe_valid_64(base, size, &lfanew)) return 0;
    const uint16_t nsec = rd_u16(base + lfanew + 6);
    const uint16_t opt_sz = rd_u16(base + lfanew + 20);
    const size_t sec_off = (size_t)lfanew + 24U + opt_sz;
    if (sec_off + (size_t)nsec * 40U > size) return 0;
    for (uint16_t i = 0; i < nsec; ++i) {
        const uint8_t* s = base + sec_off + (size_t)i * 40U;
        const uint32_t vsz = rd_u32(s + 8);
        const uint32_t va  = rd_u32(s + 12);
        const uint32_t rsz = rd_u32(s + 16);
        const uint32_t span = (vsz > rsz) ? vsz : rsz;
        const uint32_t chars = rd_u32(s + 36);
        if (target_rva >= va && target_rva < va + span) {
            return (chars & 0x02000000U) != 0; // IMAGE_SCN_MEM_DISCARDABLE (INIT section)
        }
    }
    return 0;
}

static BOOLEAN pe_find_pdata_func(const uint8_t* base, size_t size, uint32_t target_rva, uint32_t* out_begin, uint32_t* out_end) {
    uint32_t lfanew = 0;
    if (!pe_valid_64(base, size, &lfanew)) return 0;
    const uint32_t exc_rva = rd_u32(base + lfanew + 24 + 112 + 3 * 8);
    const uint32_t exc_sz  = rd_u32(base + lfanew + 24 + 112 + 3 * 8 + 4);
    if (exc_rva == 0 || exc_sz < 12 || (size_t)exc_rva + exc_sz > size) return 0;
    const uint8_t* pdata = base + exc_rva;
    for (uint32_t off = 0; off + 12 <= exc_sz; off += 12) {
        const uint32_t b = rd_u32(pdata + off);
        const uint32_t e = rd_u32(pdata + off + 4);
        if (b == 0) continue;
        if (target_rva >= b && target_rva < e) {
            if (out_begin) *out_begin = b;
            if (out_end) *out_end = e;
            return 1;
        }
    }
    return 0;
}

static void* pe_find_export(uint8_t* base, size_t size, const char* export_name) {
    uint32_t lfanew = 0;
    if (!pe_valid_64(base, size, &lfanew)) return NULL;
    const uint32_t exp_rva = rd_u32(base + lfanew + 24 + 112);
    const uint32_t exp_sz  = rd_u32(base + lfanew + 24 + 112 + 4);
    if (exp_rva == 0 || exp_sz < 40 || (size_t)exp_rva + 40 > size) return NULL;
    const uint8_t* exp_dir = base + exp_rva;
    const uint32_t num_names = rd_u32(exp_dir + 24);
    const uint32_t funcs_rva = rd_u32(exp_dir + 28);
    const uint32_t names_rva = rd_u32(exp_dir + 32);
    const uint32_t ords_rva  = rd_u32(exp_dir + 36);
    if ((size_t)names_rva + num_names * 4ULL > size) return NULL;
    if ((size_t)ords_rva + num_names * 2ULL > size) return NULL;

    size_t want_len = 0;
    while (export_name[want_len]) ++want_len;

    for (uint32_t i = 0; i < num_names; ++i) {
        const uint32_t nrva = rd_u32(base + names_rva + i * 4ULL);
        if ((size_t)nrva + want_len + 1 > size) continue;
        if (u7_memcmp(base + nrva, export_name, want_len + 1) == 0) {
            const uint16_t ord = rd_u16(base + ords_rva + i * 2ULL);
            const uint32_t frva = rd_u32(base + funcs_rva + ord * 4ULL);
            if (frva > 0 && frva < size) return base + frva;
        }
    }
    return NULL;
}

static size_t find_bytes(const uint8_t* hay, size_t hay_len, const uint8_t* pat, size_t pat_len) {
    if (!hay || !pat || pat_len == 0 || pat_len > hay_len) return (size_t)-1;
    const size_t lim = hay_len - pat_len;
    for (size_t i = 0; i <= lim; ++i) {
        if (hay[i] == pat[0] && u7_memcmp(hay + i, pat, pat_len) == 0) {
            return i;
        }
    }
    return (size_t)-1;
}

static BOOLEAN wstr_ieq_ascii(const CHAR16* a, size_t a_chars, const char* b) {
    size_t i = 0;
    while (b[i] != 0) {
        if (i >= a_chars) return 0;
        CHAR16 ca = a[i];
        char cb = b[i];
        if (ca >= u'A' && ca <= u'Z') ca = (CHAR16)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != (CHAR16)(uint8_t)cb) return 0;
        ++i;
    }
    return i == a_chars;
}

// winresume.efi also calls ExitBootServices, so it must never be mistaken for winload.
// Identified by the OriginalFilename value of its version resource. Nothing needs hooking on
// resume: the hibernated kernel image already carries every in-memory patch.
static BOOLEAN image_is_winresume(const uint8_t* base, size_t size) {
    static const CHAR16 kKey[] = u"OriginalFilename";
    static const char kName[] = "winresume";
    const size_t key = find_bytes(base, size, (const uint8_t*)kKey, sizeof(kKey));
    if (key == (size_t)-1) return 0;
    const size_t val = (key + sizeof(kKey) + 3U) & ~(size_t)3U; // value is DWORD-aligned
    const size_t name_chars = sizeof(kName) - 1U;
    if (val + name_chars * sizeof(CHAR16) > size) return 0;
    return wstr_ieq_ascii((const CHAR16*)(base + val), name_chars, kName);
}

// Optional Hyper-V Guest Crash MSR (TLFS 0x40000100..0x40000105) KeBugCheckEx stub (crashmsr=1 only)
static const uint8_t kHvCrashMsrStub[] = {
    0x49, 0x89, 0xD2,                               // mov r10, rdx (P1)
    0x89, 0xC8,                                     // mov eax, ecx (P0)
    0x31, 0xD2,                                     // xor edx, edx
    0xB9, 0x00, 0x01, 0x00, 0x40,                   // mov ecx, 40000100h
    0x0F, 0x30,                                     // wrmsr
    0x4C, 0x89, 0xD0, 0x4C, 0x89, 0xD2, 0x48, 0xC1, 0xEA, 0x20,
    0xB9, 0x01, 0x01, 0x00, 0x40, 0x0F, 0x30,       // P1
    0x4C, 0x89, 0xC0, 0x4C, 0x89, 0xC2, 0x48, 0xC1, 0xEA, 0x20,
    0xB9, 0x02, 0x01, 0x00, 0x40, 0x0F, 0x30,       // P2
    0x4C, 0x89, 0xC8, 0x4C, 0x89, 0xCA, 0x48, 0xC1, 0xEA, 0x20,
    0xB9, 0x03, 0x01, 0x00, 0x40, 0x0F, 0x30,       // P3
    0x48, 0x8B, 0x44, 0x24, 0x28, 0x48, 0x89, 0xC2, 0x48, 0xC1, 0xEA, 0x20,
    0xB9, 0x04, 0x01, 0x00, 0x40, 0x0F, 0x30,       // P4
    0x31, 0xC0, 0xBA, 0x00, 0x00, 0x00, 0x80,
    0xB9, 0x05, 0x01, 0x00, 0x40, 0x0F, 0x30,       // CTL CrashNotify=1
    0xFA, 0xF4, 0xC3                                // cli; hlt; ret
};

static void patch_ntoskrnl_in_memory(uint8_t* base, size_t size) {
    // 1. Dynamic Partitioning Policy: verify target lives in discardable INIT section (100% PatchGuard-immune)
    if (g_in_hyperv && g_cfg.hyperv_patches) {
        static const CHAR16 kNeedle[] = u"Kernel-VirtualDynamicPartitioningSupported";
        const size_t needle_bytes = sizeof(kNeedle) - sizeof(CHAR16);
        const size_t str_rva = find_bytes(base, size, (const uint8_t*)kNeedle, needle_bytes);
        if (str_rva != (size_t)-1) {
            for (size_t pos = 0; pos + 7 <= size; ++pos) {
                if (base[pos] == 0x48 && base[pos + 1] == 0x8D && (base[pos + 2] & 0xC7U) == 0x05U) {
                    const int32_t disp = rd_i32(base + pos + 3);
                    if ((int64_t)(pos + 7) + (int64_t)disp == (int64_t)str_rva) {
                        uint32_t fn_begin = 0, fn_end = 0;
                        if (pe_find_pdata_func(base, size, (uint32_t)pos, &fn_begin, &fn_end) &&
                            pe_rva_is_discardable_init(base, size, fn_begin)) {
                            const uint8_t ret_op = 0xC3;
                            write_wp_mem(base + fn_begin, &ret_op, 1);
                            g_diag.ntos_dynpart_patched = 1;
                        }
                        break;
                    }
                }
            }
        }
    }

    // 2. Universal Win7 ESU (2020-2026) spurious BugCheck 0x5D ('IBRS') guard for all modern
    //    hybrid/asymmetric x64 CPUs (Intel 12th+, AMD Zen 4/5, Hyper-V Gen 2). Zero effect on
    //    stock 2011 RTM kernels where the .pdata-verified signature is absent.
    if (g_cfg.ibrs_patch) {
        static const uint8_t kIbrsSig[] = {0xB9, 0x5D, 0x00, 0x00, 0x00, 0xBA, 0x49, 0x42, 0x52, 0x53};
        const size_t ibrs_rva = find_bytes(base, size, kIbrsSig, sizeof(kIbrsSig));
        if (ibrs_rva != (size_t)-1) {
            uint32_t fn_begin = 0, fn_end = 0;
            if (pe_find_pdata_func(base, size, (uint32_t)ibrs_rva, &fn_begin, &fn_end)) {
                const uint32_t scan_lo = (ibrs_rva > fn_begin + 24U) ? (uint32_t)(ibrs_rva - 24U) : fn_begin;
                for (uint32_t p = scan_lo; p + 3 <= (uint32_t)ibrs_rva; ++p) {
                    if (base[p] == 0x3B && base[p + 1] == 0xC2 && base[p + 2] == 0x74) {
                        const uint8_t jmp_op = 0xEB;
                        write_wp_mem(base + p + 2, &jmp_op, 1);
                        g_diag.ntos_ibrs_patched = 1;
                        break;
                    }
                }
            }
        }
    }

    // 3. Optional debug-only Crash MSR hook (OFF unless crashmsr=1 in UefiSeven.ini)
    if (g_in_hyperv && g_cfg.crash_msr) {
        void* kbce = pe_find_export(base, size, "KeBugCheckEx");
        if (kbce) {
            write_wp_mem(kbce, kHvCrashMsrStub, sizeof(kHvCrashMsrStub));
            g_diag.ntos_crashmsr_patched = 1;
        }
    }
}

static void patch_acpi_sys_in_memory(uint8_t* base, size_t size) {
    // Needed on Hyper-V Gen 2 & Hardware-Reduced / modern UEFI Class 3 platforms without legacy PM1a_CNT_BLK
    if (!(g_in_hyperv || g_acpi_rep.patched_fadt || g_acpi_rep.acpi_no_pm1a) || !g_cfg.hyperv_patches) return;

    static const uint8_t kSig[] = {0xB8, 0x80, 0x84, 0x1E, 0x00}; // mov eax, 2000000us timeout
    const size_t sig_rva = find_bytes(base, size, kSig, sizeof(kSig));
    if (sig_rva == (size_t)-1) return;
    uint32_t fn_begin = 0, fn_end = 0;
    if (!pe_find_pdata_func(base, size, (uint32_t)sig_rva, &fn_begin, &fn_end)) return;
    for (uint32_t p = (uint32_t)sig_rva; p + 4 <= fn_end; ++p) {
        if (base[p] == 0xA8 && base[p + 1] == 0x01 && base[p + 2] == 0x74) {
            const uint8_t nops[2] = {0x90, 0x90};
            write_wp_mem(base + p + 2, nops, 2);
            g_diag.acpi_enter_patched = 1;
            return;
        }
    }
}

// Match register-agnostic x64 `mov r32, [r64+0x467]` (0x8B) or `mov [r64+0x467], r32` (0x89)
// Handles optional REX prefix (0x40..0x4F, W=0), ModRM mod=10 (disp32), rm!=4 (no SIB), disp32==0x00000467.
static uint32_t match_warmreset467_insn(const uint8_t* code, size_t avail, uint8_t want_opcode) {
    if (avail < 6) return 0;
    size_t idx = 0;
    if ((code[0] & 0xF8U) == 0x40U) { // REX with W=0 (32-bit operand)
        if (avail < 7) return 0;
        idx = 1;
    }
    if (code[idx] != want_opcode) return 0;
    const uint8_t modrm = code[idx + 1];
    if ((modrm & 0xC0U) != 0x80U) return 0; // mod == 10 (disp32)
    if ((modrm & 0x07U) == 0x04U) return 0; // exclude SIB encoding
    if (rd_u32(code + idx + 2) != 0x00000467U) return 0;
    return (uint32_t)(idx + 6);
}

// Win7 hal.dll!HalReturnToFirmware(HalPowerDownRoutine=1) calls HalpPowerOff, which relies on
// legacy PM1a_CNT_BLK + HalpAcpiS5SleepType. On Hyper-V Gen 2 and ACPI 5.0 Hardware-Reduced
// UEFI it returns without cutting power and falls through to HalpAcpiReset, so Shut Down reboots.
//
// HalpPowerOff is replaced with a zero-XMM stub (at most 21 bytes) that writes the S5 SLP_TYP
// from DSDT \_S5 plus SLP_EN to PM1a_CNT_BLK and/or the ACPI 5.0 SLEEP_CONTROL_REG (I/O 0x0405
// on Hyper-V Gen 2). HalReturnToFirmware(3) (Restart) stays untouched.
static void patch_hal_poweroff_in_memory(uint8_t* base, size_t size) {
    if (!(g_in_hyperv || g_acpi_rep.acpi_no_pm1a) || !g_cfg.hyperv_patches) return;
    const uint16_t pm1a_port = (g_acpi_rep.pm1a_cnt_after > 0U && g_acpi_rep.pm1a_cnt_after <= 0xFFFFU)
        ? (uint16_t)g_acpi_rep.pm1a_cnt_after : 0U;
    const uint16_t slp_port = g_acpi_rep.sleep_ctrl_port;
    if (pm1a_port == 0U && slp_port == 0U) return;

    // Locate HalpPowerOff via exported HalReturnToFirmware -> call rel32 -> contains `out dx, ax`
    uint8_t* hrtf = (uint8_t*)pe_find_export(base, size, "HalReturnToFirmware");
    if (!hrtf || hrtf < base || (size_t)(hrtf - base) >= size) return;
    uint32_t fn_begin = 0, fn_end = 0;
    if (!pe_find_pdata_func(base, size, (uint32_t)(hrtf - base), &fn_begin, &fn_end)) return;

    static const uint8_t kOutDxAx[2] = {0x66, 0xEF}; // out dx, ax (PM1a_CNT_BLK write)
    for (uint32_t p = fn_begin; p + 5 <= fn_end; ++p) {
        if (base[p] != 0xE8) continue;
        const int32_t disp = rd_i32(base + p + 1);
        const int64_t target = (int64_t)(p + 5) + (int64_t)disp;
        if (target <= 0 || (uint64_t)target >= (uint64_t)size) continue;
        const uint32_t callee_rva = (uint32_t)target;
        uint32_t cb = 0, ce = 0;
        if (!pe_find_pdata_func(base, size, callee_rva, &cb, &ce)) continue;
        if (cb != callee_rva || ce <= cb || (ce - cb) < 32U) continue;
        if (find_bytes(base + cb, (size_t)(ce - cb), kOutDxAx, sizeof(kOutDxAx)) == (size_t)-1) continue;

        // Zero-XMM ACPI S5 power-off stub (covers both 16-bit PM1a_CNT_BLK and 8-bit ACPI 5.0 SLEEP_CONTROL_REG):
        //   cli                                         ; FA
        //   [if pm1a_port]: mov dx, pm1a; mov ax, val16; out dx, ax  (10 bytes)
        //   [if slp_port]:  mov dx, slp;  mov al, val8;  out dx, al  (7 bytes)
        //   hlt; jmp short -3                           ; F4 EB FD
        const uint8_t  s5    = (uint8_t)(g_acpi_rep.s5_slp_typ & 7U);
        const uint16_t val16 = (uint16_t)(((uint16_t)s5 << 10) | 0x2000U); // SLP_TYP[12:10] | SLP_EN(13)
        const uint8_t  val8  = (uint8_t)((s5 << 2) | 0x20U);               // SLP_TYP[4:2]   | SLP_EN(5)
        uint8_t stub[32];
        size_t n = 0;
        stub[n++] = 0xFA; // cli
        if (pm1a_port != 0U) {
            stub[n++] = 0x66; stub[n++] = 0xBA;
            stub[n++] = (uint8_t)(pm1a_port & 0xFFU);
            stub[n++] = (uint8_t)((pm1a_port >> 8) & 0xFFU);
            stub[n++] = 0x66; stub[n++] = 0xB8;
            stub[n++] = (uint8_t)(val16 & 0xFFU);
            stub[n++] = (uint8_t)((val16 >> 8) & 0xFFU);
            stub[n++] = 0x66; stub[n++] = 0xEF; // out dx, ax
        }
        if (slp_port != 0U) {
            stub[n++] = 0x66; stub[n++] = 0xBA;
            stub[n++] = (uint8_t)(slp_port & 0xFFU);
            stub[n++] = (uint8_t)((slp_port >> 8) & 0xFFU);
            stub[n++] = 0xB0; stub[n++] = val8;
            stub[n++] = 0xEE; // out dx, al
        }
        stub[n++] = 0xF4; // hlt
        stub[n++] = 0xEB; stub[n++] = 0xFD; // jmp short -3
        write_wp_mem(base + cb, stub, n);
        g_diag.hal_poweroff_patched = 1;
        return;
    }
}

static void patch_bootvid_in_memory(uint8_t* base, size_t size) {
    // Universal pure-UEFI Class 3 guard (Win8/10 model): when u7gop.sys owns the UEFI GOP
    // framebuffer (U7FB_FLAG_DISPLAY), prevent legacy bootvid.dll from calling INT 10h or
    // writing 1987 VGA ports (0x3C4/0x3D4/0x3CE) that blank real bare-metal PCIe GPU panels.
    if (!g_u7fb_display) return;
    void* vid_init = pe_find_export(base, size, "VidInitialize");
    if (!vid_init) return;
    static const uint8_t kRetFalse[3] = {0x31, 0xC0, 0xC3}; // xor eax, eax; ret
    write_wp_mem(vid_init, kRetFalse, sizeof(kRetFalse));
    g_diag.bootvid_patched = 1;
}

static void patch_hal_in_memory(uint8_t* base, size_t size) {
    patch_hal_poweroff_in_memory(base, size);

    // Universal pure-UEFI Class 3 / Hyper-V Gen 2 SMP guard: HalStartNextProcessor accesses
    // obsolete 1984 PC/AT BIOS warm-reset vector [reg+0x467] when starting AP cores (#1..N).
    if (!((g_in_hyperv && g_cfg.hyperv_patches) || g_u7fb_display) || !g_cfg.smp_patch) return;

    // Locate the unique 0x00000467 disp32 load `mov r32, [r64+0x467]` and verify the save/write/restore
    // triple (1 load + 2 stores to [base+0x467]) all live inside the exact same .pdata function.
    static const uint8_t kDisp467[4] = {0x67, 0x04, 0x00, 0x00};
    for (size_t scan = 3; scan + 4 <= size; ++scan) {
        if (base[scan] != 0x67 || u7_memcmp(base + scan, kDisp467, 4) != 0) continue;
        // Check if [scan-3..scan+4] or [scan-2..scan+4] is a valid `mov r32, [r64+0x467]`
        uint32_t insn_off = 0, insn_len = 0;
        if (scan >= 3 && (insn_len = match_warmreset467_insn(base + scan - 3, size - (scan - 3), 0x8B)) == 7) {
            insn_off = (uint32_t)(scan - 3);
        } else if (scan >= 2 && (insn_len = match_warmreset467_insn(base + scan - 2, size - (scan - 2), 0x8B)) == 6) {
            insn_off = (uint32_t)(scan - 2);
        } else {
            continue;
        }
        uint32_t fn_begin = 0, fn_end = 0;
        if (!pe_find_pdata_func(base, size, insn_off, &fn_begin, &fn_end)) continue;

        // Find the 2 matching stores (`mov [r64+0x467], r32`) inside [insn_off+insn_len .. fn_end)
        uint32_t st_off[2] = {0, 0};
        uint32_t st_len[2] = {0, 0};
        uint32_t st_cnt = 0;
        for (uint32_t p = insn_off + insn_len; p + 6 <= fn_end && st_cnt < 2; ++p) {
            const uint32_t sl = match_warmreset467_insn(base + p, fn_end - p, 0x89);
            if (sl != 0) {
                st_off[st_cnt] = p;
                st_len[st_cnt] = sl;
                ++st_cnt;
                p += sl - 1;
            }
        }
        if (st_cnt == 2) {
            static const uint8_t kNops[7] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
            write_wp_mem(base + insn_off,  kNops, insn_len);
            write_wp_mem(base + st_off[0], kNops, st_len[0]);
            write_wp_mem(base + st_off[1], kNops, st_len[1]);
            g_diag.hal_warmreset_patched = 1;
            return;
        }
    }
}

// Runs inside winload.efi Application context (NO UEFI ConOut/BS calls here!)
static EFI_STATUS EFIAPI hooked_osl_fwp_kernel_setup_phase1(NT_LOADER_PARAMETER_BLOCK* LoaderBlock) {
    restore_hook((void*)g_orig_osl_setup1, g_backup_osl_setup1);
    g_diag.osl_phase1_called = 1;

    if (LoaderBlock && LoaderBlock->OsMajorVersion == 6 && LoaderBlock->OsMinorVersion == 1) {
        NT_LIST_ENTRY* head = &LoaderBlock->LoadOrderListHead;
        uint32_t guard = 0;
        for (NT_LIST_ENTRY* cur = head->Flink; cur && cur != head && guard < 512; cur = cur->Flink, ++guard) {
            NT_KLDR_DATA_TABLE_ENTRY* ent = (NT_KLDR_DATA_TABLE_ENTRY*)cur;
            if (!ent->DllBase || ent->SizeOfImage == 0 || !ent->BaseDllName.Buffer) continue;
            const size_t nchars = ent->BaseDllName.Length / sizeof(CHAR16);
            if (wstr_ieq_ascii(ent->BaseDllName.Buffer, nchars, "ntoskrnl.exe")) {
                patch_ntoskrnl_in_memory((uint8_t*)ent->DllBase, ent->SizeOfImage);
            } else if (wstr_ieq_ascii(ent->BaseDllName.Buffer, nchars, "acpi.sys")) {
                patch_acpi_sys_in_memory((uint8_t*)ent->DllBase, ent->SizeOfImage);
            } else if (wstr_ieq_ascii(ent->BaseDllName.Buffer, nchars, "hal.dll")) {
                patch_hal_in_memory((uint8_t*)ent->DllBase, ent->SizeOfImage);
            } else if (wstr_ieq_ascii(ent->BaseDllName.Buffer, nchars, "bootvid.dll")) {
                patch_bootvid_in_memory((uint8_t*)ent->DllBase, ent->SizeOfImage);
            }
        }
    }

    return g_orig_osl_setup1(LoaderBlock);
}

static BOOLEAN hook_winload_image(uint8_t* base, size_t size) {
    static const uint8_t kEbsSig[] = {0xFF, 0x90, 0xE8, 0x00, 0x00, 0x00}; // call qword ptr [rax+0xE8]
    const size_t off = find_bytes(base, size, kEbsSig, sizeof(kEbsSig));
    if (off == (size_t)-1) return 0;
    uint32_t fn_begin = 0, fn_end = 0;
    if (!pe_find_pdata_func(base, size, (uint32_t)off, &fn_begin, &fn_end)) return 0;
    g_orig_osl_setup1 = (FN_OSL_FWP_SETUP1)(base + fn_begin);
    install_hook((void*)g_orig_osl_setup1, (void*)hooked_osl_fwp_kernel_setup_phase1, g_backup_osl_setup1);
    g_diag.hook_winload_ok = 1;
    return 1;
}

static EFI_STATUS EFIAPI hooked_bootmgr_start_boot_app(
    void* AppEntry, void* ImageBase, uint32_t ImageSize, void* ReturnArgs) {
    restore_hook((void*)g_orig_bootmgr_start, g_backup_bootmgr_start);
    if (ImageBase && ImageSize > 0x1000 && !image_is_winresume((const uint8_t*)ImageBase, ImageSize)) {
        hook_winload_image((uint8_t*)ImageBase, ImageSize);
    }
    return g_orig_bootmgr_start(AppEntry, ImageBase, ImageSize, ReturnArgs);
}

static EFI_STATUS EFIAPI hooked_bootmgfw_start_boot_app(
    void* AppEntry, void* ImageBase, uint32_t ImageSize, void* ReturnArgs) {
    restore_hook((void*)g_orig_bootmgfw_start, g_backup_bootmgfw_start);
    if (ImageBase && ImageSize > 0x1000 && !image_is_winresume((const uint8_t*)ImageBase, ImageSize)) {
        if (!hook_winload_image((uint8_t*)ImageBase, ImageSize)) {
            static const uint8_t kStartSig[] = {0x41, 0xB8, 0x09, 0x00, 0x00, 0xD0};
            const size_t off = find_bytes((const uint8_t*)ImageBase, ImageSize, kStartSig, sizeof(kStartSig));
            if (off != (size_t)-1) {
                uint32_t fn_begin = 0, fn_end = 0;
                if (pe_find_pdata_func((const uint8_t*)ImageBase, ImageSize, (uint32_t)off, &fn_begin, &fn_end)) {
                    g_orig_bootmgr_start = (FN_START_BOOT_APP)((uint8_t*)ImageBase + fn_begin);
                    install_hook((void*)g_orig_bootmgr_start, (void*)hooked_bootmgr_start_boot_app, g_backup_bootmgr_start);
                    g_diag.hook_bootmgr_ok = 1;
                }
            }
        }
    }
    return g_orig_bootmgfw_start(AppEntry, ImageBase, ImageSize, ReturnArgs);
}

void u7_bootpatch_init(EFI_SYSTEM_TABLE* st) {
    g_st = st;
    u7_config_defaults(&g_cfg);
    u7_memset(&g_acpi_rep, 0, sizeof(g_acpi_rep));
    u7_memset(&g_diag, 0, sizeof(g_diag));
    g_in_hyperv = 0;
    g_u7fb_display = 0;
}

void u7_bootpatch_configure(const U7_CONFIG* cfg, BOOLEAN in_hyperv, BOOLEAN u7fb_display) {
    if (cfg) u7_memcpy(&g_cfg, cfg, sizeof(g_cfg));
    g_in_hyperv = in_hyperv;
    g_u7fb_display = u7fb_display;
}

void u7_bootpatch_record_acpi(const ACPI_PATCH_REPORT* rep) {
    if (rep) u7_memcpy(&g_acpi_rep, rep, sizeof(g_acpi_rep));
}

EFI_STATUS u7_bootpatch_hook_bootmgfw(void* image_base, uint64_t image_size) {
    if (!image_base || image_size < 0x1000) return EFI_INVALID_PARAMETER;
    static const uint8_t kStartSig[] = {0x41, 0xB8, 0x09, 0x00, 0x00, 0xD0};
    const size_t off = find_bytes((const uint8_t*)image_base, (size_t)image_size, kStartSig, sizeof(kStartSig));
    if (off == (size_t)-1) return EFI_NOT_FOUND;
    uint32_t fn_begin = 0, fn_end = 0;
    if (!pe_find_pdata_func((const uint8_t*)image_base, (size_t)image_size, (uint32_t)off, &fn_begin, &fn_end)) {
        return EFI_NOT_FOUND;
    }
    g_orig_bootmgfw_start = (FN_START_BOOT_APP)((uint8_t*)image_base + fn_begin);
    install_hook((void*)g_orig_bootmgfw_start, (void*)hooked_bootmgfw_start_boot_app, g_backup_bootmgfw_start);
    g_diag.hook_bootmgfw_ok = 1;
    return EFI_SUCCESS;
}

void u7_bootpatch_on_exit_boot_services(void) {
    static BOOLEAN printed = 0;
    if (!g_cfg.verbose || printed || !g_st) return;
    printed = 1;
    u7_puts(g_st, u"\r\n[UefiSeven-Next] Pre-ExitBootServices Summary:\r\n");
    u7_puts(g_st, g_acpi_rep.patched_madt ? u"  ACPI MADT PCAT_COMPAT : PATCHED\r\n" : u"  ACPI MADT PCAT_COMPAT : unchanged\r\n");
    u7_puts(g_st, g_acpi_rep.patched_fadt ? u"  ACPI FADT 32b Backfill: PATCHED\r\n" : u"  ACPI FADT 32b Backfill: unchanged\r\n");
    u7_puts(g_st, g_acpi_rep.patched_dsdt ? u"  ACPI DSDT VMBus _HID  : PATCHED\r\n" : u"  ACPI DSDT VMBus _HID  : unchanged\r\n");
    u7_puts(g_st, g_acpi_rep.installed_u7fb ? u"  ACPI U7FB GOP Table   : INSTALLED\r\n" : u"  ACPI U7FB GOP Table   : off\r\n");
    u7_puts(g_st, g_diag.hook_bootmgfw_ok ? u"  Hook bootmgfw         : OK\r\n" : u"  Hook bootmgfw         : skipped\r\n");
    u7_puts(g_st, g_diag.osl_phase1_called ? u"  winload Phase1        : EXECUTED\r\n" : u"  winload Phase1        : skipped\r\n");
    u7_puts(g_st, g_diag.ntos_dynpart_patched ? u"  ntoskrnl DynPart      : PATCHED (INIT)\r\n" : u"  ntoskrnl DynPart      : n/a\r\n");
    u7_puts(g_st, g_diag.ntos_ibrs_patched ? u"  ntoskrnl IBRS 0x5D    : PATCHED\r\n" : u"  ntoskrnl IBRS 0x5D    : n/a\r\n");
    u7_puts(g_st, g_diag.acpi_enter_patched ? u"  acpi.sys EnterAcpi    : PATCHED\r\n" : u"  acpi.sys EnterAcpi    : n/a\r\n");
    u7_puts(g_st, g_diag.hal_warmreset_patched ? u"  hal.dll SMP WarmReset : PATCHED\r\n" : u"  hal.dll SMP WarmReset : n/a\r\n");
    u7_puts(g_st, g_diag.hal_poweroff_patched ? u"  hal.dll UEFI PowerOff : PATCHED\r\n" : u"  hal.dll UEFI PowerOff : n/a\r\n");
    u7_puts(g_st, g_diag.bootvid_patched ? u"  bootvid.dll VGA Guard : PATCHED\r\n" : u"  bootvid.dll VGA Guard : n/a\r\n");
    u7_puts(g_st, g_diag.ntos_crashmsr_patched ? u"  ntoskrnl CrashMSR     : ENABLED\r\n" : u"  ntoskrnl CrashMSR     : OFF\r\n");
    if (g_st->BootServices && g_st->BootServices->Stall) {
        g_st->BootServices->Stall(1500000);
    }
}
