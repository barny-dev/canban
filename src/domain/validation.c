#include "validation.h"
#include <stdint.h>

static int ascii_letter(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static int digit(unsigned char c) { return c >= '0' && c <= '9'; }

int cb_valid_id(const char *text, size_t length)
{
    if (!text || length != 32) return 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)text[i];
        if (!digit(c) && !(c >= 'a' && c <= 'f')) return 0;
    }
    return 1;
}

int cb_valid_prefix(const char *text, size_t length)
{
    if (!text || length < 2 || length > 12 || !ascii_letter((unsigned char)text[0])) return 0;
    for (size_t i = 1; i < length; ++i)
        if (!ascii_letter((unsigned char)text[i]) && !digit((unsigned char)text[i])) return 0;
    return 1;
}

int cb_valid_text(const char *text, size_t length, size_t maximum,
                  int allow_empty, int allow_multiline)
{
    if (!text || length > maximum || (!allow_empty && !length)) return 0;
    const unsigned char *p = (const unsigned char *)text;
    for (size_t i = 0; i < length;) {
        uint32_t cp;
        unsigned n;
        unsigned char c = p[i];
        if (c < 0x80) { cp = c; n = 1; }
        else if (c >= 0xc2 && c <= 0xdf) { cp = c & 0x1f; n = 2; }
        else if (c >= 0xe0 && c <= 0xef) { cp = c & 0x0f; n = 3; }
        else if (c >= 0xf0 && c <= 0xf4) { cp = c & 0x07; n = 4; }
        else return 0;
        if (n > length - i) return 0;
        for (unsigned j = 1; j < n; ++j) {
            if ((p[i + j] & 0xc0) != 0x80) return 0;
            cp = (cp << 6) | (p[i + j] & 0x3f);
        }
        if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) ||
            (n == 4 && cp < 0x10000) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff)) return 0;
        if ((cp < 0x20 && !(allow_multiline && (cp == 9 || cp == 10))) ||
            (cp >= 0x7f && cp <= 0x9f)) return 0;
        i += n;
    }
    return 1;
}

int cb_valid_date(const char *text, size_t length)
{
    static const unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (!text || length != 10 || text[4] != '-' || text[7] != '-') return 0;
    for (size_t i = 0; i < length; ++i)
        if (i != 4 && i != 7 && !digit((unsigned char)text[i])) return 0;
    unsigned y = (unsigned)(text[0]-'0')*1000u + (unsigned)(text[1]-'0')*100u +
                 (unsigned)(text[2]-'0')*10u + (unsigned)(text[3]-'0');
    unsigned m = (unsigned)(text[5]-'0')*10u + (unsigned)(text[6]-'0');
    unsigned d = (unsigned)(text[8]-'0')*10u + (unsigned)(text[9]-'0');
    if (!y || !m || m > 12 || !d) return 0;
    unsigned limit = days[m-1];
    if (m == 2 && (y % 4 == 0) && (y % 100 != 0 || y % 400 == 0)) ++limit;
    return d <= limit;
}
