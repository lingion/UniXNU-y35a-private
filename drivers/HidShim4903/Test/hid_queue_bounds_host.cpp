// SPDX-License-Identifier: BSD-2-Clause-Patent
// DataQueueProducer::enqueueStream reads head and tail from client-writable
// shared memory: out-of-range values must be rejected without writing, and the
// free-space test in the wrapped case must not overflow.
#include "../HidEventWire12.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

#define CHECK(c)                                                   \
  do {                                                             \
    ++g_checks;                                                    \
    if (!(c)) {                                                    \
      ++g_failures;                                                \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
    }                                                              \
  } while (0)

constexpr uint32_t kSize = 64;

// Heap-exact mapping so that ASan catches any write past the queue.
struct Queue {
  uint8_t *mem;
  hidwire12::DataQueueProducer producer;

  Queue(uint32_t head, uint32_t tail) {
    const uint32_t bytes = hidwire12::DataQueueProducer::bytesFor(kSize);
    mem = static_cast<uint8_t *>(malloc(bytes));
    if (!mem) abort();
    CHECK(producer.attach(mem, bytes, kSize));
    hidwire12::put32(mem + hidwire12::kQueueOffHead, head);
    hidwire12::put32(mem + hidwire12::kQueueOffTail, tail);
  }
  ~Queue() { free(mem); }
  uint32_t head() const { return hidwire12::get32(mem + hidwire12::kQueueOffHead); }
  uint32_t tail() const { return hidwire12::get32(mem + hidwire12::kQueueOffTail); }
};

void caseExactFill() {
  Queue q(0, 0);
  uint8_t payload[kSize - 4];
  memset(payload, 0x5a, sizeof(payload));
  CHECK(q.producer.enqueueStream(payload, sizeof(payload), false, nullptr));
  CHECK(q.tail() == kSize);
  CHECK(!q.producer.enqueueStream(payload, 1, false, nullptr));
  CHECK(q.tail() == kSize);
  CHECK(q.head() == 0);
}

void caseHeadAtQueueSizeAccepted() {
  const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  Queue full(kSize, kSize);
  CHECK(full.producer.enqueueStream(data, sizeof(data), false, nullptr));
  CHECK(full.tail() == 12);
  Queue wrapped(kSize, 0);
  CHECK(wrapped.producer.enqueueStream(data, sizeof(data), false, nullptr));
  CHECK(wrapped.tail() == 12);
}

void caseTailBeyondQueueRejected() {
  const uint8_t data[8] = {0};
  Queue q(40, kSize + 4);
  CHECK(!q.producer.enqueueStream(data, sizeof(data), false, nullptr));
  CHECK(q.tail() == kSize + 4);
  CHECK(q.head() == 40);
}

void caseHeadBeyondQueueRejected() {
  uint8_t payload[40];
  memset(payload, 0x33, sizeof(payload));
  Queue q(1000, 60);
  CHECK(!q.producer.enqueueStream(payload, sizeof(payload), false, nullptr));
  CHECK(q.tail() == 60);
  CHECK(q.head() == 1000);
}

void caseWrappedFreeSpaceNoOverflow() {
  const uint8_t byte = 0;
  Queue q(30, 10);
  CHECK(!q.producer.enqueueStream(&byte, 0xfffffffau, false, nullptr));
  CHECK(q.tail() == 10);
}

}  // namespace

int main() {
  caseExactFill();
  caseHeadAtQueueSizeAccepted();
  caseTailBeyondQueueRejected();
  caseHeadBeyondQueueRejected();
  caseWrappedFreeSpaceNoOverflow();
  printf("hid_queue_bounds_host: %u checks, %u failures\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
