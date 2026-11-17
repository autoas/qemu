#ifndef __STD_IO_H__
#define __STD_IO_H__
#include <stdint.h>

/* the freestanding libc of infras/libraries/libc provides the std_ prefixed
 * implementations, map the standard names onto them */
int std_sprintf(char *buf, const char *format, ...);
int std_printf(const char *fmt, ...);
int puts(const char *pstr);
int putchar(int c);

#define sprintf std_sprintf
#define printf std_printf

void outb(uint32_t port, uint8_t value);
char inb(uint32_t port);
#endif