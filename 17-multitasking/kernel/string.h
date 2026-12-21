/*
 * string.h —— 核心自己的最小字串/記憶體函式庫
 * 核心不能使用標準 C 函式庫（libc 依賴作業系統，而我們就是作業系統），
 * 所以需要的函式都要自己寫。另外 GCC 即使在 -ffreestanding 下，
 * 仍可能自動產生 memset/memcpy 呼叫，所以這兩個一定要提供。
 */
#ifndef STRING_H
#define STRING_H

#include <stddef.h>

void *memset(void *dst, int value, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int memcmp(const void *a, const void *b, size_t n);

#endif
