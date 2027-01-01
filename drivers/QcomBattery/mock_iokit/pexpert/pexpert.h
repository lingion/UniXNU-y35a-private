// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- PE_parse_boot_argn (pexpert/pexpert.h, xnu-4903).
// The mock parses one key at a time: when the key equals the configured
// boot-arg and the value fits, the value is stored and 1 is returned.

#ifndef MOCK_PEXPERT_PEXPERT_H
#define MOCK_PEXPERT_PEXPERT_H

#include <stddef.h>
#include <stdint.h>

extern "C" {
int PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_len);
char *PE_boot_args(void);
}

#endif  // MOCK_PEXPERT_PEXPERT_H
