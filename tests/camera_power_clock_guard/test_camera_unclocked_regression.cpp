#include <cstdio>
#include <cstdint>
#include "y35a_cam_ro_paddr_window_v1.h"

static unsigned map_calls;
alignas(8) static uint8_t pages[2][4096];
extern "C" vm_offset_t ml_io_map(vm_offset_t pa, vm_size_t len) {
  ++map_calls;
  if (len != 4096) return 0;
  return reinterpret_cast<vm_offset_t>(pages[pa == Y35A_CAM_RO_CCI_WINDOW_PA ? 1 : 0]);
}
int main() {
  y35a_cam_ro_window_ctx_t context;
  y35a_cam_ro_window_clear(&context);
  const int result = y35a_cam_ro_window_bind(&context);
  uint32_t word = 0xa5a5a5a5u;
  const int read_result = y35a_cam_ro_window_read32(&context, Y35A_CAM_RO_CAMSS_WINDOW_PA, &word);
  if (result == 0 || read_result == 0 || map_calls != 0 || word != 0xa5a5a5a5u) {
    std::printf("FAIL unclocked default must deny: bind=%d read=%d maps=%u reads=%u word=%08x\n",
                result, read_result, map_calls, context.reads, word);
    return 1;
  }
  std::printf("PASS unclocked default denied before mapping/read: maps=%u reads=%u\n",
              map_calls, context.reads);
  return 0;
}
