/*
 * Minimal freestanding <string.h> for the RISC-V target build.
 * The implementations live in src/kernel/string.c.
 */
#ifndef METRON_FREESTANDING_STRING_H
#define METRON_FREESTANDING_STRING_H

#include <stddef.h>

void *memset(void *s, int c, size_t n);
void *memcpy(void *dest, const void *src, size_t n);
void *memmove(void *dest, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
char *strncpy(char *dest, const char *src, size_t n);

#endif
