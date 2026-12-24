// libc_min.c — the two C library routines GCC may call on its own
//
// The build links no C library (-nostdlib), but the compiler is allowed to
// turn struct zeroing and copies into calls to memset and memcpy, so they
// must exist. Plain byte loops: nothing here is performance-critical. The
// attribute stops GCC recognising each loop as a memset/memcpy and calling
// itself.

#include <stddef.h>

#define NO_LIBCALL __attribute__((optimize("no-tree-loop-distribute-patterns")))

NO_LIBCALL void *memset(void *dst, int value, size_t n) {
  unsigned char *d = (unsigned char *)dst;
  while (n--) {
    *d++ = (unsigned char)value;
  }
  return dst;
}

NO_LIBCALL void *memcpy(void *dst, const void *src, size_t n) {
  unsigned char *d       = (unsigned char *)dst;
  const unsigned char *s = (const unsigned char *)src;
  while (n--) {
    *d++ = *s++;
  }
  return dst;
}
