#ifndef DISPLAY_SLEEP_WAKE_CONTRACT_H
#define DISPLAY_SLEEP_WAKE_CONTRACT_H
/* Pure-memory contract only: no IOKit, register, MMIO, or hardware callbacks. */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DSW_HARDWARE_GATE 0u
#define DSW_WAKE_DEBOUNCE_MS 250u
#define DSW_BACKLIGHT_OFF_TIMEOUT_MS 500u
#define DSW_WAKE_TIMEOUT_MS 2000u
#define DSW_RECOVERY_TIMEOUT_MS 3000u
typedef enum { DSW_ON=0, DSW_QUIESCING=1, DSW_OFF=2, DSW_WAKING=3, DSW_RECOVERY=4 } dsw_state;
typedef enum { DSW_EV_LOCK=0, DSW_EV_BACKLIGHT_OFF_ACK=1, DSW_EV_WAKE_EDGE=2, DSW_EV_FRAME_READY=3, DSW_EV_BACKLIGHT_ON_ACK=4, DSW_EV_TIMEOUT=5 } dsw_event;
typedef struct { dsw_state state; uint64_t entered_ms,last_wake_ms; uint8_t wake_seen,framebuffer_preserved,backlight_off_confirmed,backlight_on_confirmed; } dsw_context;
typedef enum { DSW_OK=0, DSW_REJECTED=1, DSW_IGNORED=2 } dsw_result;
static inline void dsw_init(dsw_context *c,uint64_t now) { if(!c)return; c->state=DSW_ON;c->entered_ms=now;c->last_wake_ms=0;c->wake_seen=0;c->framebuffer_preserved=1;c->backlight_off_confirmed=0;c->backlight_on_confirmed=1; }
static inline int dsw_state_valid(dsw_state s) { return s>=DSW_ON&&s<=DSW_RECOVERY; }
static inline int dsw_touch_allowed(const dsw_context *c) {
#ifdef DSW_MUTANT_ALLOW_TOUCH_OFF
(void)c;return 1;
#else
return c&&dsw_state_valid(c->state)&&c->state==DSW_ON&&DSW_HARDWARE_GATE==0u;
#endif
}
static inline dsw_result dsw_step(dsw_context *c,dsw_event e,uint64_t now) {
if(!c||!dsw_state_valid(c->state))return DSW_REJECTED;
switch(c->state) {
case DSW_ON: if(e!=DSW_EV_LOCK)return DSW_REJECTED;c->state=DSW_QUIESCING;c->entered_ms=now;c->backlight_off_confirmed=0;c->backlight_on_confirmed=0;c->wake_seen=0;c->framebuffer_preserved=0;return DSW_OK;
case DSW_QUIESCING: if(e==DSW_EV_BACKLIGHT_OFF_ACK){c->backlight_off_confirmed=1;c->state=DSW_OFF;c->entered_ms=now;return DSW_OK;}if(e==DSW_EV_TIMEOUT&&now>=c->entered_ms&&now-c->entered_ms>=DSW_BACKLIGHT_OFF_TIMEOUT_MS){c->state=DSW_RECOVERY;c->entered_ms=now;return DSW_OK;}return DSW_REJECTED;
case DSW_OFF: if(e==DSW_EV_WAKE_EDGE){if(c->wake_seen&&now-c->last_wake_ms<DSW_WAKE_DEBOUNCE_MS)return DSW_IGNORED;c->wake_seen=1;c->last_wake_ms=now;c->state=DSW_WAKING;c->entered_ms=now;return DSW_OK;}if(e==DSW_EV_TIMEOUT&&now>=c->entered_ms&&now-c->entered_ms>=DSW_RECOVERY_TIMEOUT_MS){c->state=DSW_RECOVERY;c->entered_ms=now;return DSW_OK;}return DSW_REJECTED;
case DSW_WAKING: if(e==DSW_EV_WAKE_EDGE){if(now>=c->last_wake_ms&&now-c->last_wake_ms<DSW_WAKE_DEBOUNCE_MS)return DSW_IGNORED;return DSW_REJECTED;}if(e==DSW_EV_FRAME_READY){c->framebuffer_preserved=1;return DSW_OK;}if(e==DSW_EV_BACKLIGHT_ON_ACK&&c->framebuffer_preserved&&c->backlight_off_confirmed){c->backlight_on_confirmed=1;c->state=DSW_ON;c->entered_ms=now;return DSW_OK;}if(e==DSW_EV_TIMEOUT&&now>=c->entered_ms&&now-c->entered_ms>=DSW_WAKE_TIMEOUT_MS){c->state=DSW_RECOVERY;c->entered_ms=now;return DSW_OK;}return DSW_REJECTED;
case DSW_RECOVERY: if(e==DSW_EV_TIMEOUT&&now>=c->entered_ms&&now-c->entered_ms>=DSW_RECOVERY_TIMEOUT_MS){c->state=DSW_ON;c->entered_ms=now;c->wake_seen=0;c->backlight_off_confirmed=0;c->backlight_on_confirmed=1;return DSW_OK;}return DSW_REJECTED;
default:return DSW_REJECTED;
}}
#ifdef __cplusplus
}
#endif
#endif
