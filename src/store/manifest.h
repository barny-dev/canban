#ifndef CANBAN_MANIFEST_H
#define CANBAN_MANIFEST_H
#include <stddef.h>
#include <stdint.h>

typedef struct cb_manifest {
    char database_id[33];
    uint64_t checkpoint_sequence;
} cb_manifest;
typedef enum cb_manifest_status {
    CB_MANIFEST_OK, CB_MANIFEST_INVALID, CB_MANIFEST_UNSUPPORTED,
    CB_MANIFEST_OUT_OF_MEMORY
} cb_manifest_status;
/* Both operations initialize outputs before any fallible action. */
cb_manifest_status cb_manifest_decode(const char *json, size_t length, cb_manifest *out);
cb_manifest_status cb_manifest_encode(const cb_manifest *manifest, char **out, size_t *length);
#endif
