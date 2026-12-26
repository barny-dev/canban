#include "canban/fs.h"

#include <string.h>

int cb_fs_path_valid(const char *path, int allow_root)
{
    const char *component;
    if (!path) return 0;
    if (!*path) return allow_root != 0;
    if (*path == '/') return 0;
    component = path;
    for (const char *p = path;; ++p) {
        if (*p == '\\' || *p == ':') return 0; /* Windows separator, on every platform */
        if (*p == '/' || *p == '\0') {
            size_t length = (size_t)(p - component);
            if (!length || (length == 1 && component[0] == '.') ||
                (length == 2 && component[0] == '.' && component[1] == '.')) return 0;
            if (!*p) return 1;
            component = p + 1;
        }
    }
}
