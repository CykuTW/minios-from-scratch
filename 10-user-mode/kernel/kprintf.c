/*
 * kprintf.c —— 簡化版 printf
 * ---------------------------------------------------------------------------
 * 可變參數用 GCC 內建的 <stdarg.h>（屬於「獨立環境（freestanding）」可用的
 * 標頭檔，不依賴 libc）。
 */
#include <stdarg.h>
#include <stdint.h>
#include "kprintf.h"
#include "vga.h"

/* 把無號整數以指定進位制轉成字串並輸出；width/pad 用來做 %08x 這類對齊 */
static void print_number(uint64_t value, int base, int width, char pad)
{
    const char *digits = "0123456789abcdef";
    char buf[32];
    int i = 0;

    do {                                /* 由低位數往高位數產生，存成倒序 */
        buf[i++] = digits[value % base];
        value /= base;
    } while (value);

    while (i < width)                   /* 不足寬度就補 pad 字元 */
        buf[i++] = pad;

    while (i--)                         /* 倒序輸出 = 正確順序 */
        vga_putc(buf[i]);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            vga_putc(*fmt);
            continue;
        }

        fmt++;                          /* 跳過 '%' */

        /* 解析寬度，例如 %08x 的 "08" */
        char pad = ' ';
        int width = 0;
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');

        /* 'l' 代表參數是 64 位元的 long */
        int is_long = 0;
        if (*fmt == 'l') {
            is_long = 1;
            fmt++;
        }

        switch (*fmt) {
        case 'c':
            vga_putc((char)va_arg(ap, int));
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            vga_puts(s ? s : "(null)");
            break;
        }
        case 'd': {
            int64_t v = is_long ? va_arg(ap, int64_t) : va_arg(ap, int);
            if (v < 0) {
                vga_putc('-');
                v = -v;
            }
            print_number((uint64_t)v, 10, width, pad);
            break;
        }
        case 'u':
            print_number(is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int), 10, width, pad);
            break;
        case 'x':
            print_number(is_long ? va_arg(ap, uint64_t) : va_arg(ap, unsigned int), 16, width, pad);
            break;
        case 'p':                       /* 指標：固定印成 0x + 16 位十六進位 */
            vga_puts("0x");
            print_number((uint64_t)va_arg(ap, void *), 16, 16, '0');
            break;
        case '%':
            vga_putc('%');
            break;
        default:                        /* 不認得的格式就原樣印出 */
            vga_putc('%');
            vga_putc(*fmt);
            break;
        }
    }

    va_end(ap);
}
