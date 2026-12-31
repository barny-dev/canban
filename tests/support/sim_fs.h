#ifndef CANBAN_SIM_FS_H
#define CANBAN_SIM_FS_H
#include "canban/fs.h"
#include <stddef.h>
#include <stdint.h>

typedef struct cb_sim_fs cb_sim_fs;
/* Bounded deterministic simulator for tests. Synchronizing a file persists its
 * contents; synchronizing a directory persists its immediate namespace. */
cb_sim_fs *cb_sim_fs_create(void);
void cb_sim_fs_destroy(cb_sim_fs *sim);
cb_fs *cb_sim_fs_interface(cb_sim_fs *sim);
void cb_sim_fs_crash(cb_sim_fs *sim);
/* Fail one numbered subsequent operation before it takes effect; zero disables.
 * Close and unlock still consume the handle when this fault fires. */
void cb_sim_fs_fail_after(cb_sim_fs *sim, size_t invocation);
void cb_sim_fs_short_writes(cb_sim_fs *sim, size_t max_bytes);
void cb_sim_fs_short_reads(cb_sim_fs *sim, size_t max_bytes);
/* The next file flush takes effect but returns an I/O error. */
void cb_sim_fs_fail_next_flush_after_effect(cb_sim_fs *sim);
/* The next file write takes effect but returns an I/O error. */
void cb_sim_fs_fail_next_write_after_effect(cb_sim_fs *sim);
size_t cb_sim_fs_calls(const cb_sim_fs *sim);
/* True when the configured before-effect fault has not yet fired. */
int cb_sim_fs_fault_pending(const cb_sim_fs *sim);
/* Test oracles for the distinct capacity and after-effect failures. */
size_t cb_sim_fs_capacity_faults(const cb_sim_fs *sim);
int cb_sim_fs_after_effect_pending(const cb_sim_fs *sim);
/* Preserve the filesystem image from just before the injected failure.  The
 * next crash uses that image, discarding effects of error-path cleanup. */
void cb_sim_fs_interrupt_at_fault(cb_sim_fs *sim);
/* Model selected unsynchronized file bytes reaching storage before a crash.
 * The prefix may extend, but may not roll back, already durable bytes. */
cb_fs_status cb_sim_fs_persist_prefix(cb_sim_fs *sim,const char *path,size_t length);
#endif

