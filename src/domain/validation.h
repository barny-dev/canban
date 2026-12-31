#ifndef CANBAN_VALIDATION_H
#define CANBAN_VALIDATION_H

#include <stddef.h>

/* Inputs are explicit byte spans; embedded NUL is rejected. */
int cb_valid_id(const char *text, size_t length);
int cb_valid_prefix(const char *text, size_t length);
int cb_valid_text(const char *text, size_t length, size_t maximum,
                  int allow_empty, int allow_multiline);
int cb_valid_date(const char *text, size_t length);

#endif
