#include "u7_modules.h"

void u7_config_defaults(U7_CONFIG* cfg) {
    u7_memset(cfg, 0, sizeof(*cfg));
    cfg->verbose = 0;
    cfg->skiperrors = 1;
    cfg->force_fakevesa = 0;
    cfg->force_u7fb = 0;
    cfg->gop_acpi_table = 1;
    cfg->hyperv_patches = 1;
    cfg->smp_patch = 1;
    cfg->ibrs_patch = 1;
    cfg->crash_msr = 0;
    cfg->loaded_from_ini = 0;
}

static char ascii_lower(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    return c;
}

static BOOLEAN key_eq(const char* k, size_t klen, const char* lit) {
    size_t i = 0;
    while (lit[i] != 0) {
        if (i >= klen) return 0;
        if (ascii_lower(k[i]) != lit[i]) return 0;
        ++i;
    }
    return i == klen;
}

static BOOLEAN parse_bool_val(const char* v, size_t vlen) {
    if (vlen == 0) return 0;
    if (v[0] == '1' || ascii_lower(v[0]) == 't' || ascii_lower(v[0]) == 'y') return 1;
    return 0;
}

static void parse_ini_buffer(const char* buf, size_t len, U7_CONFIG* cfg) {
    size_t i = 0;
    while (i < len) {
        // Skip leading whitespace/newlines
        while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) ++i;
        if (i >= len) break;
        size_t line_start = i;
        while (i < len && buf[i] != '\r' && buf[i] != '\n') ++i;
        size_t line_end = i;

        // Strip comments (; or #) and section headers ([...])
        if (buf[line_start] == ';' || buf[line_start] == '#' || buf[line_start] == '[') continue;

        // Find '='
        size_t eq = line_start;
        while (eq < line_end && buf[eq] != '=') ++eq;
        if (eq >= line_end) continue;

        size_t ks = line_start, ke = eq;
        while (ke > ks && (buf[ke - 1] == ' ' || buf[ke - 1] == '\t')) --ke;

        size_t vs = eq + 1, ve = line_end;
        // Strip inline comments (; or #) on value side
        for (size_t c = vs; c < ve; ++c) {
            if (buf[c] == ';' || buf[c] == '#') {
                ve = c;
                break;
            }
        }
        while (vs < ve && (buf[vs] == ' ' || buf[vs] == '\t')) ++vs;
        while (ve > vs && (buf[ve - 1] == ' ' || buf[ve - 1] == '\t')) --ve;

        const char* k = buf + ks;
        const size_t klen = ke - ks;
        const char* v = buf + vs;
        const size_t vlen = ve - vs;

        if (key_eq(k, klen, "verbose")) {
            cfg->verbose = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "skiperrors")) {
            cfg->skiperrors = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "forcefallback") || key_eq(k, klen, "force_fakevesa") ||
                   key_eq(k, klen, "fakevesa")) {
            cfg->force_fakevesa = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "force_u7fb") || key_eq(k, klen, "force_gop")) {
            cfg->force_u7fb = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "gop_acpi") || key_eq(k, klen, "u7fb")) {
            cfg->gop_acpi_table = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "hyperv_patches")) {
            cfg->hyperv_patches = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "smp_patch")) {
            cfg->smp_patch = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "ibrs_patch")) {
            cfg->ibrs_patch = parse_bool_val(v, vlen);
        } else if (key_eq(k, klen, "crashmsr") || key_eq(k, klen, "crash_msr")) {
            cfg->crash_msr = parse_bool_val(v, vlen);
        }
    }
}

// Extract directory of currently loaded EFI image from its FilePath Device Path
static BOOLEAN build_sibling_ini_path(const EFI_DEVICE_PATH_PROTOCOL* fp, CHAR16* out, size_t max_chars) {
    if (!fp || max_chars < 32) return 0;
    size_t pos = 0;
    const uint8_t* p = (const uint8_t*)fp;
    for (;;) {
        const uint8_t type = p[0];
        const uint8_t subtype = p[1];
        const uint16_t len = (uint16_t)((uint16_t)p[2] | ((uint16_t)p[3] << 8));
        if (len < 4) break;
        if (type == 0x7F) break;
        if (type == 0x04 && subtype == 0x04 && len > 4) {
            const size_t nchars = (len - 4) / sizeof(CHAR16);
            const CHAR16* s = (const CHAR16*)(p + 4);
            if (pos > 0 && out[pos - 1] != u'\\' && s[0] != u'\\' && pos + 1 < max_chars) {
                out[pos++] = u'\\';
            }
            for (size_t i = 0; i < nchars && s[i] != 0 && pos + 1 < max_chars; ++i) {
                out[pos++] = s[i];
            }
        }
        p += len;
    }
    // Trim filename down to last backslash
    size_t slash = pos;
    while (slash > 0 && out[slash - 1] != u'\\') --slash;
    static const CHAR16 kIniName[] = u"UefiSeven.ini";
    const size_t ini_chars = (sizeof(kIniName) / sizeof(CHAR16)) - 1;
    if (slash + ini_chars + 1 >= max_chars) return 0;
    for (size_t i = 0; i < ini_chars; ++i) out[slash + i] = kIniName[i];
    out[slash + ini_chars] = 0;
    return 1;
}

static BOOLEAN try_read_ini(EFI_FILE_PROTOCOL* root, const CHAR16* path, U7_CONFIG* cfg) {
    EFI_FILE_PROTOCOL* f = NULL;
    if (EFI_ERROR(root->Open(root, &f, path, EFI_FILE_MODE_READ, 0)) || !f) {
        return 0;
    }
    char buf[2048];
    UINTN sz = sizeof(buf) - 1;
    EFI_STATUS st = f->Read(f, &sz, buf);
    f->Close(f);
    if (EFI_ERROR(st) || sz == 0) return 0;
    buf[sz] = 0;
    parse_ini_buffer(buf, (size_t)sz, cfg);
    cfg->loaded_from_ini = 1;
    return 1;
}

void u7_config_load(EFI_BOOT_SERVICES* bs, EFI_LOADED_IMAGE_PROTOCOL* self_li, U7_CONFIG* cfg) {
    u7_config_defaults(cfg);
    if (!bs || !self_li || !self_li->DeviceHandle) return;

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* fs = NULL;
    if (EFI_ERROR(bs->HandleProtocol(self_li->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&fs)) || !fs) {
        return;
    }
    EFI_FILE_PROTOCOL* root = NULL;
    if (EFI_ERROR(fs->OpenVolume(fs, &root)) || !root) {
        return;
    }

    CHAR16 sibling[260];
    if (build_sibling_ini_path(self_li->FilePath, sibling, 260) && try_read_ini(root, sibling, cfg)) {
        root->Close(root);
        return;
    }
    static const CHAR16* kFallbacks[] = {
        u"\\EFI\\Microsoft\\Boot\\UefiSeven.ini",
        u"\\efi\\microsoft\\boot\\UefiSeven.ini",
        u"\\EFI\\BOOT\\UefiSeven.ini",
        u"\\EFI\\Boot\\UefiSeven.ini",
        u"\\efi\\boot\\UefiSeven.ini"
    };
    for (size_t i = 0; i < (sizeof(kFallbacks) / sizeof(kFallbacks[0])); ++i) {
        if (try_read_ini(root, kFallbacks[i], cfg)) break;
    }
    root->Close(root);
}
