/* Negative control: y35a_smb358_write_register / y35a_vmbms_write_data must
 * not exist. This source must FAIL to compile (undeclared identifier),
 * proving the stage4 header defines no write entry point. */
#include "y35a_batt_stage4_smb358_vmbms_real_ro_v1.h"

int main(void) {
  uint8_t v = 0;
  return y35a_smb358_write_register(0, 0, 0x03u, v);
}
