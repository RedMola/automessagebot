/* Minimal startup for the Meowbit (STM32F401RE): vector table, C runtime
 * setup and the few memory helpers the emulator core needs. */
#include <stdint.h>

extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern int main(void);

void Reset_Handler(void) {
  uint32_t* src = &_sidata;
  for (uint32_t* dst = &_sdata; dst < &_edata;) *dst++ = *src++;
  for (uint32_t* dst = &_sbss; dst < &_ebss;) *dst++ = 0;
  main();
  for (;;) {
  }
}

static void hang(void) {
  for (;;) {
  }
}

__attribute__((section(".isr_vector"), used))
void (*const g_vectors[16])(void) = {
    (void (*)(void))&_estack,
    Reset_Handler,
    hang, hang, hang, hang, hang, hang,
    hang, hang, hang, hang, hang, hang, hang, hang,
};

void* memcpy(void* dst, const void* src, unsigned len) {
  volatile uint8_t* d = (volatile uint8_t*)dst;
  const volatile uint8_t* s = (const volatile uint8_t*)src;
  while (len--) *d++ = *s++;
  return dst;
}

void* memmove(void* dst, const void* src, unsigned len) {
  volatile uint8_t* d = (volatile uint8_t*)dst;
  const volatile uint8_t* s = (const volatile uint8_t*)src;
  if (d < s) {
    while (len--) *d++ = *s++;
  } else {
    d += len;
    s += len;
    while (len--) *--d = *--s;
  }
  return dst;
}

void* memset(void* dst, int value, unsigned len) {
  volatile uint8_t* d = (volatile uint8_t*)dst;
  while (len--) *d++ = (uint8_t)value;
  return dst;
}

/* Single threaded C++ guard variables (function local statics). */
int __cxa_guard_acquire(void* guard) { return *(volatile char*)guard == 0; }
void __cxa_guard_release(void* guard) { *(volatile char*)guard = 1; }
void __cxa_guard_abort(void* guard) { (void)guard; }

int memcmp(const void* a, const void* b, unsigned len) {
  const uint8_t* x = (const uint8_t*)a;
  const uint8_t* y = (const uint8_t*)b;
  while (len--) {
    if (*x != *y) return (int)*x - (int)*y;
    x++;
    y++;
  }
  return 0;
}
