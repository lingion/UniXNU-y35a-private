# Phase-B user-space HID design (Y35A, xnu-4903, iOS 12)

Status: design only. Nothing here is implemented or verified on device.
Phase A (now in tree): `HidShim4903` provides a minimal `IOHIDDevice` subclass surface so that `NativeHidDigitizer` can be compiled and linked into the kernel and can publish a digitizer node. Phase A does not deliver events to user space.
Phase B goal: real finger contacts reach `backboardd`, so SpringBoard receives touch input.

## 1. Event path

```
Synaptics RMI4 controller (I2C, QUP)
        |  RmiCore: F11/F12 report parsing
        v
NativeHidDigitizer (IOService, kernel)
        |  dispatchDigitizerEvent(contacts[], timestamp)
        v
Y35ATouchEventService : IOHIDEventService    (kernel, new in Phase B)
        |  dispatchEvent(IOHIDEvent *)
        v
IOHIDEventServiceUserClient / IOHIDEventQueue (shared memory ring)
        |  mach notification port, IODataQueue entries
        v
IOHIDFamily user-space: IOHIDEventSystem (inside backboardd)
        |  IOHIDServiceClient, event filters, display association
        v
backboardd -> BKHIDEventDispatcher -> SpringBoard / UIKit
```

Invariant: every contact report produced by `RmiCore` produces exactly one parent digitizer event, carrying one child finger event per active or just-released contact, in the order the controller reported them. The order does not depend on how many contacts are active.

## 2. Kernel side: IOHIDEventService subclass

- Class `Y35ATouchEventService`, provider `NativeHidDigitizer`, matched by an `IOProviderClass` personality published from `NativeHidDigitizer::start()`.
- Properties that backboardd relies on to classify the service:
  - `PrimaryUsagePage` = 0x0D (Digitizer), `PrimaryUsage` = 0x04 (Touch Screen)
  - `DeviceUsagePairs` = [{0x0D, 0x04}]
  - `Built-In` = true, `Transport` = "I2C", `Product` = "Y35A Touch"
  - `SurfaceDimensions` (width and height in 16.16 fixed millimetres), taken from the panel size in the device tree
  - `DisplayIntegrated` = true, so the event system attaches the service to the main display
- Phase A `HidShim4903` headers are replaced by the real IOHIDFamily kernel headers that match xnu-4903 (IOHIDFamily-1090 era). The shim must be removed from the include path in the same change, otherwise `<IOKit/hid/IOHIDDevice.h>` keeps resolving to the shim.
- Link: IOHIDFamily is a kext on iOS 12, not part of the kernel. Two options, to be chosen by the main controller:
  1. Static: build the needed IOHIDEventService and IOHIDEvent objects from IOHIDFamily open source into `libQcomInput.a`. Simple to force-load, but the class names must not clash with a later loaded IOHIDFamily kext.
  2. Kext dependency: ship IOHIDFamily from the iOS 12 kernelcache and declare an OSBundleLibraries dependency. Closer to stock, but requires prelinking support for kexts in our boot path, which does not exist yet.
  Recommendation: option 1 for bring-up, recorded as a known deviation.

## 3. IOHIDEvent touch report format

For each controller frame:

- Parent: `IOHIDEvent::withType(kIOHIDEventTypeDigitizer)` with
  - transducer type = `kIOHIDDigitizerTransducerTypeHand`
  - `kIOHIDEventFieldDigitizerEventMask` = union of child masks
  - `kIOHIDEventFieldIsBuiltIn` = 1
  - timestamp = `mach_absolute_time()` at the moment the I2C read completed (not at dispatch time)
- Child per contact: `IOHIDEvent::digitizerEvent(timestamp, kIOHIDDigitizerTransducerTypeFinger, index, identity, eventMask, buttonMask, x, y, z, tipPressure, barrelPressure, range, touch, options)`
  - `index` = RMI finger slot (0..9)
  - `identity` = stable id for the life of one touch, assigned on touch-down and released on lift-off; slots are not reused within the same frame
  - `x`, `y` = normalized 16.16 fixed values in 0..1, computed from controller max X/Y read from F11/F12 query registers; rotation and flip applied here, from device tree properties
  - `range` and `touch` = 1 while the finger is down; on lift-off one final child with both 0
  - `eventMask` bits: `Range`, `Touch`, `Position`, `Identity` set according to what changed since the previous frame
  - `majorRadius`, `minorRadius` from F12 width data if present, else a constant
- Rule: a lift-off must always be reported, even if the controller drops the slot silently. `NativeHidDigitizer` keeps the previous frame's slot set and synthesizes the release for any slot that disappeared.

## 4. User-space delivery: user client and shared memory queue

- `IOHIDEventService` already implements the user client path. `newUserClient()` creates `IOHIDEventServiceUserClient`, which owns an `IOHIDEventServiceQueue` (an `IOSharedDataQueue` subclass).
- The queue memory is mapped into the client through `clientMemoryForType()`. Each entry is a serialized IOHIDEvent (`IOHIDEvent::readBytes`). The client is woken through the notification port set with `registerNotificationPort()` when the queue goes from empty to non-empty.
- Queue size: start with 16 KB; one ten-finger frame is under 1.5 KB, so this holds more than ten frames during a backboardd stall. On overflow, the oldest frames are dropped and a log counter is increased; a lift-off frame must never be dropped (reserve space for it).
- `IOHIDLibUserClient` is the device-level interface used by `IOHIDDeviceRef` clients. backboardd does not need it for touch, because it consumes events from `IOHIDEventService`. It is only required if a raw HID report descriptor is published, which Phase B does not plan to do.
- Entitlements and sandbox: backboardd already holds the HID event system entitlements on stock iOS 12. Our AMFI and trust cache work (W3-2) must keep backboardd's entitlements intact; no new entitlement is introduced.

## 5. backboardd integration contract

backboardd accepts the service when all of the following hold. These are the acceptance criteria for Phase B:

1. `IOHIDEventSystemClient` lists a service with usage pair 0x0D/0x04 and `Built-In` = 1 (check with `hidutil list` equivalent or an `IOHIDEventSystemClientCopyServices` probe binary).
2. The service is associated with the main display (`DisplayIntegrated` plus the display created by the W4-2 framebuffer and IOMobileFramebuffer work).
3. A tap produces, in order, one touch-down frame, zero or more move frames, and one lift-off frame, each with the same identity, and SpringBoard reacts.

Dependencies: the display service from W4-2 must exist before backboardd starts, otherwise there is no display to associate the digitizer with.

## 6. Test plan

- Host: extend `drivers/QcomTouch/Test/touch_host.cpp` with a fake event service that records the sequence of parent and child events; contract test that locks event order and the forced lift-off (red-green: drop a slot in the fake controller and confirm the test fails without the synthesizer).
- Kernel syntax: keep the gnu++11, gnu++14 and gnu++17 `-fsyntax-only -Werror` gate from this wave, with real IOHIDFamily headers in place of the shim.
- CI: `r208-input-validation.yml` already watches `drivers/QcomTouch/**` and `drivers/HidShim4903/**`; add the IOHIDFamily source directory to its path filter when it lands.
- Device: only after the main controller approves a boot test; not part of this wave.

## 7. Open questions for the main controller

1. Static IOHIDFamily objects (option 1) or kext dependency (option 2).
2. Exact panel dimensions and orientation source in the Y35A device tree.
3. Whether a raw HID report descriptor is ever wanted (it would bring IOHIDLibUserClient into scope).
