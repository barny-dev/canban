#ifndef CANBAN_CHECKPOINT_H
#define CANBAN_CHECKPOINT_H
#include "canban/fs.h"
#include "manifest.h"
#include <stddef.h>
#include <stdint.h>

typedef enum cb_checkpoint_action { CB_CHECKPOINT_MKDIR, CB_CHECKPOINT_PUT,
                                     CB_CHECKPOINT_DELETE, CB_CHECKPOINT_RMDIR } cb_checkpoint_action;
typedef struct cb_checkpoint_step {
    cb_checkpoint_action action;
    const char *directory; /* direct parent, "" denotes database root */
    const char *path;
    const char *temporary; /* PUT only */
    const void *data;
    size_t size;
} cb_checkpoint_step;
typedef struct cb_checkpoint_segment { uint64_t number, last_sequence; } cb_checkpoint_segment;
typedef enum cb_checkpoint_status {
    CB_CHECKPOINT_OK, CB_CHECKPOINT_INVALID, CB_CHECKPOINT_BEFORE_FRONTIER,
    CB_CHECKPOINT_FRONTIER_UNKNOWN, CB_CHECKPOINT_RECLAIM_FAILED
} cb_checkpoint_status;
/* Steps are prepared in dependency order: directory creation before children,
 * and card removals before their board. Any non-OK I/O result requires the
 * caller to stop writes and reopen, except RECLAIM_FAILED, which is retriable. */
cb_checkpoint_status cb_checkpoint_run(cb_fs *fs, const cb_manifest *manifest,
    const cb_checkpoint_step *steps, size_t step_count,
    const cb_checkpoint_segment *segments, size_t segment_count,
    uint64_t active_segment);
#endif
