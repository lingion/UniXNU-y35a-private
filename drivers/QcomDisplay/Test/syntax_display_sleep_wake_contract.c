#include "../display_sleep_wake_contract.h"
#if !defined(__aarch64__) || !defined(__APPLE__)
#error "arm64 Apple target required"
#endif
#if __ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__ != 120000
#error "iOS 12.0 deployment target required"
#endif
int display_sleep_wake_contract_syntax(void)
{
    dsw_context c;
    dsw_init(&c, 0);
    return dsw_touch_allowed(&c);
}
