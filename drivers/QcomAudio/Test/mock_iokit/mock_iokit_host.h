// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- host-side control surface of the mock IOKit. Included by
// the host test only; the kernel driver never includes this file.

#ifndef MOCK_IOKIT_HOST_H
#define MOCK_IOKIT_HOST_H

#include <stdint.h>

struct OSMetaClass;

extern "C" {
/* Meta class table. Register every class the test wants to look up by
 * name; mock_object_conforms walks the super chain of the object itself. */
void mock_register_meta(const OSMetaClass *meta);

/* OSObject allocation counters. */
uint32_t mock_new_live();
uint32_t mock_new_total();
void mock_reset_counters();

/* IOService lifecycle counters. */
uint32_t mock_super_start_calls();
uint32_t mock_super_stop_calls();
uint32_t mock_register_calls();
const char *mock_last_registered_class();
uint32_t mock_attach_calls();
uint32_t mock_detach_calls();
uint32_t mock_terminate_calls();
void mock_reset_lifecycle_counters();

/* IOLog capture. */
uint32_t mock_log_count();
const char *mock_log_line(uint32_t index);
uint32_t mock_log_contains(const char *needle);
void mock_log_clear();

/* IOMalloc / IOFree tracking. */
uint32_t mock_iomalloc_total();
uint32_t mock_iomalloc_live();
uint32_t mock_iofree_unknown();
void mock_reset_alloc_counters();

/* IOLock tracking. */
uint32_t mock_iolock_total();
uint32_t mock_iolock_live();
uint32_t mock_iolock_lock_calls();
uint32_t mock_iolock_unlock_calls();
void mock_reset_lock_counters();

/* Buffer allocations made by the mock memory descriptors. */
uint32_t mock_buf_total();
uint32_t mock_buf_live();
void mock_reset_buf_counters();

/* PE_parse_boot_argn mock. */
void mock_set_boot_arg(const char *key, unsigned long long value, int present);
const char *mock_last_boot_arg_key();
uint32_t mock_boot_arg_calls();
void mock_reset_boot_arg();
void mock_set_boot_line(const char *line);

/* Fake kernel absolute time (mach_absolute_time). */
void mock_reset_time();
void mock_advance_ns(uint64_t ns);
uint64_t mock_abs_time();

/* IOWorkLoop / IOTimerEventSource tracking. */
uint32_t mock_workloop_live();
uint32_t mock_timer_live();
uint32_t mock_timer_add_calls();
uint32_t mock_timer_remove_calls();
uint32_t mock_timer_cancel_calls();
uint32_t mock_timer_disable_calls();
uint32_t mock_timer_settimeout_calls();
uint32_t mock_timer_settimeout_us_total();
uint32_t mock_timer_fire_calls();
void mock_reset_timer_counters();
/* Deliver one timer timeout: runs the callback of the most recently created
 * live timer (armed or not) once. Returns 1 when a timer was fired. */
int mock_timer_fire();

/* IOUserClient::sendNotification capture (4CC in `type`). */
uint32_t mock_note_count();
int mock_note_get(uint32_t index, uint32_t *port, unsigned long *ref,
                  uint32_t *type);
uint32_t mock_note_contains(uint32_t fourcc);
void mock_note_clear();
uint32_t mock_note_copy(uint32_t index, uint8_t *out, uint32_t capacity,
                        int32_t *option, uint32_t *timeout);
void mock_note_set_send_result(int32_t result);
uint32_t mock_note_kernel_copy(uint32_t index, uint8_t *out, uint32_t capacity);
}

#endif  // MOCK_IOKIT_HOST_H
