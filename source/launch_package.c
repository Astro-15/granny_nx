#include "runtime.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>

static const char *const k_supported_packages[] = NX_PACKAGE_LIST;
#define K_SUPPORTED_COUNT (sizeof(k_supported_packages) / sizeof(k_supported_packages[0]))

/* Package that was actually selected (for logging and diagnostics). */
char nx_selected_package[GRNYX_APK_PACKAGE_CAP] = "com.aim.racing";

/* Returns the index in k_supported_packages or -1 when the APK is unsupported. */
static int probe_candidate(const char *path, uint32_t *version) {
    GrnyxApkInfo info = {0};
    GRNYX_LOGCI("BOOT", "main probe begin path=%s", path);
    GrnyxResult rc = grnyx_package_probe(path, &info);
    int index = -1;
    if (rc == GRNYX_OK) {
        for (size_t i = 0; i < K_SUPPORTED_COUNT; ++i) {
            if (!strcmp(info.package_name, k_supported_packages[i])) { index = (int)i; break; }
        }
    }
    if (index < 0) {
        GRNYX_LOGCW("BOOT", "main probe rejected result=%d package=%s path=%s",
                    (int)rc, info.package_name, path);
        return -1;
    }
    *version = info.version_code;
    GRNYX_LOGCI("BOOT", "main probe accepted version=%s code=%u arm64=%zu path=%s",
                info.version_name, info.version_code, info.arm64_lib_count, path);
    return index;
}

/* Optional NX_ROOT/package.txt: first line names the package to launch. */
static bool read_package_preference(const char *root, char out[GRNYX_APK_PACKAGE_CAP]) {
    char file[GRNYX_APK_PATH_CAP];
    int n = snprintf(file, sizeof(file), "%s/package.txt", root);
    out[0] = 0;
    if (n < 0 || (size_t)n >= sizeof(file)) return false;
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    char line[GRNYX_APK_PACKAGE_CAP] = {0};
    if (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                       line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
        memcpy(out, line, len + 1);
    }
    fclose(f);
    return out[0] != 0;
}

bool nx_select_package(const char *root, char path[GRNYX_APK_PATH_CAP]) {
    path[0] = 0;
    DIR *dir = opendir(root);
    if (!dir) {
        GRNYX_LOGCE("BOOT", "Cannot open %s errno=%d", root, errno);
        return false;
    }
    /* Best (highest versionCode) candidate per supported package. */
    char best_path[K_SUPPORTED_COUNT][GRNYX_APK_PATH_CAP];
    uint32_t best_version[K_SUPPORTED_COUNT];
    bool have[K_SUPPORTED_COUNT];
    memset(best_path, 0, sizeof(best_path));
    memset(best_version, 0, sizeof(best_version));
    memset(have, 0, sizeof(have));
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            int error = errno;
            closedir(dir);
            if (error) {
                GRNYX_LOGCE("BOOT", "Cannot scan %s errno=%d", root, error);
                return false;
            }
            break;
        }
        if (!grnyx_package_is_source_name(entry->d_name)) continue;
        char candidate[GRNYX_APK_PATH_CAP];
        int n = snprintf(candidate, sizeof(candidate), "%s/%s", root, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(candidate)) continue;
        struct stat st;
        if (stat(candidate, &st) || !S_ISREG(st.st_mode)) continue;
        uint32_t version;
        int index = probe_candidate(candidate, &version);
        if (index < 0) continue;
        /* Stable ordering when two distributions have the same versionCode. */
        if (!have[index] || version > best_version[index] ||
            (version == best_version[index] && strcmp(candidate, best_path[index]) < 0)) {
            memcpy(best_path[index], candidate, (size_t)n + 1);
            best_version[index] = version;
            have[index] = true;
        }
    }
    char preferred[GRNYX_APK_PACKAGE_CAP];
    const bool has_pref = read_package_preference(root, preferred);
    int chosen = -1;
    if (has_pref) {
        for (size_t i = 0; i < K_SUPPORTED_COUNT; ++i)
            if (have[i] && !strcmp(preferred, k_supported_packages[i])) { chosen = (int)i; break; }
        if (chosen < 0)
            GRNYX_LOGCW("BOOT", "package.txt asks for %s but no matching APK/XAPK was found", preferred);
    }
    for (size_t i = 0; chosen < 0 && i < K_SUPPORTED_COUNT; ++i)
        if (have[i]) chosen = (int)i;
    if (chosen < 0) {
        GRNYX_LOGCE("BOOT", "No supported ARM64 APK or XAPK in %s (supported: %s, %s)", root,
                    k_supported_packages[0], K_SUPPORTED_COUNT > 1 ? k_supported_packages[1] : "-");
        return false;
    }
    memcpy(path, best_path[chosen], strlen(best_path[chosen]) + 1);
    snprintf(nx_selected_package, sizeof(nx_selected_package), "%s", k_supported_packages[chosen]);
    GRNYX_LOGCI("BOOT", "main selected package=%s code=%u path=%s",
                nx_selected_package, best_version[chosen], path);
    return true;
}
