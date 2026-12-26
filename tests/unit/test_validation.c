#include "validation.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
int main(void)
{
    const char *id = "0123456789abcdef0123456789abcdef";
    assert(cb_valid_id(id, strlen(id)) && !cb_valid_id("../etc", 6));
    assert(cb_valid_prefix("CDB2", 4) && !cb_valid_prefix("2C", 2));
    assert(cb_valid_text("Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87", 10, 512, 0, 0));
    assert(!cb_valid_text("\xc0\x80", 2, 512, 0, 0));
    assert(!cb_valid_text("\xed\xa0\x80", 3, 512, 0, 0));
    assert(!cb_valid_text("a\0b", 3, 512, 0, 1));
    assert(cb_valid_text("a\nb", 3, 512, 0, 1));
    assert(!cb_valid_text("a\nb", 3, 512, 0, 0));
    assert(cb_valid_date("2000-02-29", 10));
    assert(!cb_valid_date("1900-02-29", 10));
    assert(!cb_valid_date("2026-04-31", 10));
    return 0;
}
