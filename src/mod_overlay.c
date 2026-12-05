#include "mod_overlay.h"

#include <stdio.h>
#include <string.h>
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
    return s_root[0] != '\0';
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
    if ((size_t)snprintf(out, out_size, "%s/%s", s_root, key) >= out_size)
        return 0;
    if (stat(out, &st) != 0 || !S_ISREG(st.st_mode))
        return 0;
    return 1;
}
