#ifndef ULTRA64_LIBC_H
#define ULTRA64_LIBC_H

#include "stddef.h"

void osSyncPrintf(const char* fmt, ...);

/*
 * The original console builds provide these libultra-compatible declarations.
 * Emscripten already declares bzero/bcopy/bcmp in its standard headers with
 * size_t lengths, so do not redeclare them for the browser platform.
 */
#if !defined(PLATFORM_WEB)
#if defined(__GNUC__) && defined(NON_MATCHING)
void bzero(void* __s, unsigned int __n);
int bcmp(const void* __sl, const void* __s2, unsigned int __n);
void bcopy(const void* __src, void* __dest, unsigned int __n);
#else
void bzero(void* __s, int __n);
int bcmp(const void* __sl, const void* __s2, int __n);
void bcopy(const void* __src, void* __dest, int __n);
#endif
#endif

#endif
