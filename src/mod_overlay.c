#include "mod_overlay.h"

#include "mod_catalog.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

static char s_root[1024];

int mod_overlay_init(const char *root)
{
    size_t n;

    if (root == NULL || root[0] == '\0')
        return -1;
    n = strlen(root);
    if (n >= sizeof s_root)
        return -1;
    memcpy(s_root, root, n + 1);
    while (n > 1 && (s_root[n - 1] == '/' || s_root[n - 1] == '\\'))
        s_root[--n] = '\0';
    return 0;
}

int mod_overlay_enabled(void)
{
    return s_root[0] != '\0' || mod_catalog_count() > 0;
}

int mod_overlay_key(const char *relative, char *out, size_t out_size)
{
    size_t o = 0;
    const char *p;

    if (relative == NULL || out == NULL || out_size == 0)
        return -1;
    if (relative[0] == '\0' || relative[0] == '/' || relative[0] == '\\')
        return -1;
    /* A drive letter or a colon anywhere is a full guest path, not a relative
     * one; the caller is expected to pass the remainder after the rules. */
    if (strchr(relative, ':') != NULL)
        return -1;

    for (p = relative; *p; p++) {
        char c = *p;

        if (c == '\\' || c == '/') {
            /* Collapse repeats and drop a leading separator. */
            if (o == 0 || out[o - 1] == '/')
                continue;
            c = '/';
        } else if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
        if (o + 2 >= out_size)
            return -1;
        out[o++] = c;
    }
    if (o == 0)
        return -1;
    while (o > 0 && out[o - 1] == '/')
        o--;
    out[o] = '\0';

    /* Reject "." and ".." components; an overlay may never escape its root. */
    {
        char *part = out;
        while (part != NULL && *part != '\0') {
            char *slash = strchr(part, '/');
            size_t len = slash ? (size_t)(slash - part) : strlen(part);
            if ((len == 1 && part[0] == '.') || (len == 2 && part[0] == '.' && part[1] == '.'))
                return -1;
            part = slash ? slash + 1 : NULL;
        }
    }
    return 0;
}

int mod_overlay_resolve(const char *relative, char *out, size_t out_size)
{
    char key[1024];
    struct stat st;

    if (!mod_overlay_enabled())
        return 0;
    if (mod_overlay_key(relative, key, sizeof key) != 0)
        return 0;
    if (mod_catalog_count() > 0)
        return mod_catalog_resolve(key, out, out_size);
    if ((size_t)snprintf(out, out_size, "%s/%s", s_root, key) >= out_size)
        return 0;
    if (stat(out, &st) != 0 || !S_ISREG(st.st_mode))
        return 0;
    return 1;
}

/* Open dispositions and the access bits that make an open a write. Values are
 * the Xbox NT constants; the kernel passes them through unchanged. */
#define DISP_FILE_OPEN      1u
#define DISP_FILE_OPEN_IF   3u
#define ACCESS_DELETE       0x00010000u
#define ACCESS_FILE_WRITE   0x00000002u
#define ACCESS_APPEND       0x00000004u
#define ACCESS_WRITE_EA     0x00000010u
#define ACCESS_WRITE_ATTR   0x00000100u
#define ACCESS_GENERIC_WRITE 0x40000000u
#define ACCESS_GENERIC_ALL  0x10000000u

static int prefix_ci(const char *s, const char *prefix, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        char a = s[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a == '\0' || a != b)
            return 0;
    }
    return 1;
}

static int read_only_open(unsigned disposition, unsigned access)
{
    unsigned writes = ACCESS_DELETE | ACCESS_FILE_WRITE | ACCESS_APPEND
                    | ACCESS_WRITE_EA | ACCESS_WRITE_ATTR
                    | ACCESS_GENERIC_WRITE | ACCESS_GENERIC_ALL;

    if (disposition != DISP_FILE_OPEN && disposition != DISP_FILE_OPEN_IF)
        return 0;
    return (access & writes) == 0;
}

int mod_overlay_guest_key(const char *guest_path, char *out, size_t out_size)
{
    const char *rest = NULL;
    size_t i;

    if (guest_path == NULL)
        return -1;
    if ((guest_path[0] == 'd' || guest_path[0] == 'D') && guest_path[1] == ':'
        && (guest_path[2] == '\\' || guest_path[2] == '/'))
        rest = guest_path + 3;
    else if (strlen(guest_path) > 12
             && (guest_path[0] == 'z' || guest_path[0] == 'Z') && guest_path[1] == ':'
             && (guest_path[2] == '\\' || guest_path[2] == '/')
             && prefix_ci(guest_path + 3, "filecache", 9)
             && (guest_path[12] == '\\' || guest_path[12] == '/'))
        rest = guest_path + 13;
    if (rest == NULL || rest[0] == '\0')
        return -1;
    (void)i;
    return mod_overlay_key(rest, out, out_size);
}

int mod_overlay_asset_path(const char *guest_path, unsigned disposition,
                           unsigned options, unsigned access,
                           char *out, unsigned out_size)
{
    char key[1024];
    char host[1024];
    size_t i;

    (void)options;
    if (getenv("RECOMP_OVERLAY_DEBUG"))
        fprintf(stderr, "[OVERLAY?] %s disp=%u access=%08x\n", guest_path, disposition, access);
    if (!mod_overlay_enabled())
        return 0;
    /* A directory open must stay a directory; the overlay serves files only. */
    if ((options & 0x00000001u) != 0)
        return 0;
    if (!read_only_open(disposition, access))
        return 0;
    if (mod_overlay_guest_key(guest_path, key, sizeof key) != 0)
        return 0;
    if (!mod_overlay_resolve(key, host, sizeof host))
        return 0;
    if (strlen(host) >= out_size)
        return 0;
    memcpy(out, host, strlen(host) + 1);

    /* One line per distinct guest path: the disc path and the cache path of
     * the same asset are separate lines, but repeated opens of one are not. */
    {
        static char seen[64][1024];
        static unsigned seen_count;
        for (i = 0; i < seen_count; i++)
            if (strcmp(seen[i], guest_path) == 0)
                return 1;
        if (seen_count < 64) {
            memcpy(seen[seen_count], guest_path, strlen(guest_path) + 1);
            seen_count++;
        }
        fprintf(stderr, "[OVERLAY] %s -> %s\n", guest_path, host);
        fflush(stderr);
    }
    return 1;
}

