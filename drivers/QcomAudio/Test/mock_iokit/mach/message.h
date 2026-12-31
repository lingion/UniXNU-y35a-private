// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- minimal Mach message subset matching xnu-4903
// osfmk/mach/message.h for host-side tests of mach_msg_send_from_kernel_with_options.

#ifndef MOCK_MACH_MESSAGE_H
#define MOCK_MACH_MESSAGE_H

#include <IOKit/IOTypes.h>
#include <stdint.h>

typedef uint32_t mach_msg_bits_t;
typedef uint32_t mach_msg_size_t;
typedef int32_t mach_msg_id_t;
typedef int32_t mach_msg_option_t;
typedef uint32_t mach_msg_timeout_t;
typedef int32_t mach_msg_return_t;

#define MACH_MSG_SUCCESS 0
#define MACH_MSG_TYPE_COPY_SEND 19
#define MACH_SEND_TIMEOUT 0x00000010
#define MACH_MSG_TIMEOUT_NONE ((mach_msg_timeout_t)0)
#define MACH_MSGH_BITS(remote, local) ((remote) | ((local) << 8))

struct mach_msg_header_t {
  mach_msg_bits_t msgh_bits;
  mach_msg_size_t msgh_size;
  mach_port_t msgh_remote_port;
  mach_port_t msgh_local_port;
  mach_port_t msgh_voucher_port;
  mach_msg_id_t msgh_id;
};

#endif  // MOCK_MACH_MESSAGE_H
