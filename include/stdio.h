#ifndef _MI_STDIO_H
#define _MI_STDIO_H

#include <stddef.h>
#include <stdarg.h>

int printf(const char *format, ...);
int puts(const char *s);
int snprintf(char *str, size_t size, const char *format, ...);
int vsnprintf(char *str, size_t size, const char *format, va_list ap);

#endif
