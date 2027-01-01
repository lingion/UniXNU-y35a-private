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

/* ml_io_map mock: returns the configured host buffer for each of the two
 * 0x1000 windows (CAMSS then CCI), or 0 when fail_at selects that call. */
void mock_set_io_map(void *camss_buf, void *cci_buf, int fail_at);
uint32_t mock_io_map_calls();
void mock_reset_io_map();
}

#endif  // MOCK_IOKIT_HOST_H
