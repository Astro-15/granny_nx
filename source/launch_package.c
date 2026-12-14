#include "runtime.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>

static bool probe_candidate(const char *path, uint32_t *version) {
    GrnyxApkInfo info = {0};
    GRNYX_LOGCI("BOOT", "main probe begin path=%s", path);
    GrnyxResult rc = grnyx_package_probe(path, &info);
    if (rc != GRNYX_OK || strcmp(info.package_name, NX_PACKAGE)) {
        GRNYX_LOGCW("BOOT", "main probe rejected result=%d package=%s path=%s",
                    (int)rc, info.package_name, path);
        return false;
    }
    *version = info.version_code;
    GRNYX_LOGCI("BOOT", "main probe accepted version=%s code=%u arm64=%zu path=%s",
                info.version_name, info.version_code, info.arm64_lib_count, path);
    return true;
}

bool nx_select_package(const char *root, char path[GRNYX_APK_PATH_CAP]) {
    path[0] = 0;
    DIR *dir = opendir(root);
    if (!dir) {
        GRNYX_LOGCE("BOOT", "Cannot open %s errno=%d", root, errno);
        return false;
    }
    uint32_t best = 0;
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
        if (!probe_candidate(candidate, &version)) continue;
        /* Stable ordering when two distributions have the same versionCode. */
        if (!path[0] || version > best || (version == best && strcmp(candidate, path) < 0)) {
            memcpy(path, candidate, (size_t)n + 1);
            best = version;
        }
    }
    if (!path[0]) {
        GRNYX_LOGCE("BOOT", "No supported ARM64 APK or XAPK for %s in %s", NX_PACKAGE, root);
        return false;
    }
    GRNYX_LOGCI("BOOT", "main selected code=%u path=%s", best, path);
    return true;
}
