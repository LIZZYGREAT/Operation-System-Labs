#ifndef __LIBS_DEFS_H__
#define __LIBS_DEFS_H__

/* Minimal host-side subset of libs/defs.h for scheduler unit tests. */

#ifndef NULL
#define NULL ((void *)0)
#endif

#define __always_inline inline __attribute__((always_inline))

typedef long long bool;
typedef char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
typedef long long intptr_t;
typedef unsigned long long uintptr_t;
typedef uintptr_t size_t;

#define offsetof(type, member) ((size_t)(&((type *)0)->member))
#define to_struct(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

#endif /* !__LIBS_DEFS_H__ */
