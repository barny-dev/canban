#include "canban/fs.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
int main(void)
{
    assert(cb_fs_path_valid("", 1));
    assert(!cb_fs_path_valid("", 0));
    assert(cb_fs_path_valid("journal/000000000001.log", 0));
    assert(cb_fs_path_valid("boards/abcdef/cards", 0));
    assert(!cb_fs_path_valid("/journal", 0));
    assert(!cb_fs_path_valid("journal/../database.json", 0));
    assert(!cb_fs_path_valid("./a", 0));
    assert(!cb_fs_path_valid("a//b", 0));
    assert(!cb_fs_path_valid("a/", 0));
    assert(!cb_fs_path_valid("a\\b", 0));
    assert(!cb_fs_path_valid("C:relative", 0));
    assert(!cb_fs_path_valid(NULL, 1));
    return 0;
}
