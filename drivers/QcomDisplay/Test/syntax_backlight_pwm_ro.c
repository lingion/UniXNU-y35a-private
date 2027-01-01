#include "../pd1502_dtb10_backlight_pwm_ro_spec.h"
#if !defined(__aarch64__) || !defined(__APPLE__)
#error "arm64 Apple target required"
#endif
#if __ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__ != 120000
#error "iOS 12.0 deployment target required"
#endif
int pd1502_backlight_spec_syntax(void)
{
    return blro_hardware_access_allowed();
}
