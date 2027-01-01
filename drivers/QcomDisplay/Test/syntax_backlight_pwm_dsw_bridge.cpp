#include "../BacklightPwmDswBridge.h"
#if !defined(__aarch64__) || !defined(__APPLE__)
#error "arm64 Apple target required"
#endif
#if __ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__ != 120000
#error "iOS 12.0 deployment target required"
#endif
int backlight_pwm_dsw_bridge_syntax()
{
    displaycore::BacklightPwmDswBridge b;
    b.init(0);
    return b.touchSuspended() ? 1 : 0;
}
