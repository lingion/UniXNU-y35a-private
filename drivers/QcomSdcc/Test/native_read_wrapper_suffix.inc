static unsigned checks = 0, failures = 0;
static void check(bool ok, const char *name) {
  ++checks; if (!ok) ++failures;
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
}
int main() {
  NativeSdcc device;
  check(device.readSectors(100, 4096) == kIOReturnIOError &&
        !native_sdcc_ready && native_sdcc_read_failures == 1 &&
        device.cache.revokes == 1 && messages.size() == 1 && device.ports.samples == 2,
        "first real failure revokes child, updates ready, emits one diagnostic");
  check(messages.size() == 1 &&
        messages[0].find("lba=100 bytes=4096 error=2 status=0x00208000 cmd=18") != std::string::npos &&
        messages[0].find("present_after_abort=0x00000800 clock_after_abort=0x0007") != std::string::npos,
        "diagnostic keeps original error and labels register samples as post-abort");
  device.card.error = 4;
  for (unsigned i = 0; i < 100; ++i) device.readSectors(101 + i, 512);
  check(native_sdcc_read_failures == 101 && messages.size() == 1 &&
        device.ports.samples == 2, "100 cascades add no log lines or register samples");
  const unsigned calls = device.card.calls;
  check(device.readSectors(8191, 1024) == kIOReturnBadArgument &&
        device.readSectors(100, 513) == kIOReturnBadArgument &&
        device.readSectors(100, 0) == kIOReturnBadArgument && device.card.calls == calls &&
        messages.size() == 1, "invalid requests remain rejected before transport");
  device.card.succeed = true;
  device.card.ready = true;
  check(device.readSectors(100, 4096) == kIOReturnSuccess &&
        native_sdcc_read_requests == 1 && native_sdcc_sectors_read == 8 &&
        native_sdcc_read_failures == 101 && messages.size() == 1,
        "successful wrapper read preserves accounting without new telemetry");
  std::printf("NativeSdcc wrapper: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
