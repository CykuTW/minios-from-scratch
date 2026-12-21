/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 5 章：第一次用 C 語言寫核心。
 * 從這裡開始，我們有了 VGA 顯示驅動與 kprintf，可以方便地輸出訊息。
 */
#include "vga.h"
#include "kprintf.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();

    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 5: C kernel\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("==============================\n\n");

    kprintf("Hello from C! kmain() is at %p\n", (void *)kmain);
    kprintf("kprintf test: dec=%d neg=%d hex=0x%x pad=[%08x] str=%s char=%c\n",
            1234, -56, 0xBEEF, 0x2A, "ok", 'Z');

    /* 顯示 16 種前景色 */
    kprintf("\nVGA colors: ");
    for (int c = 0; c < 16; c++) {
        vga_set_color((enum vga_color)c, VGA_BLACK);
        kprintf("#");
    }
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("\n\nKernel finished. Halting.\n");

    for (;;)
        hlt();
}
