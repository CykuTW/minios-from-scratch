/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 8 章：鍵盤輸入。有了輸入和輸出，就能和使用者互動了。
 */
#include "vga.h"
#include "kprintf.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 8: Keyboard\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("============================\n\n");

    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    kprintf("[kernel] IDT, PIC, timer and keyboard initialized.\n");
    sti();

    kprintf("[kernel] Start typing! (Enter = new line, Backspace = delete)\n\n> ");

    /* 簡單的打字機：讀一個字元就印一個字元 */
    int line_len = 0;
    for (;;) {
        char c = keyboard_getchar();
        if (c == '\b') {
            if (line_len > 0) {         /* 不能刪掉提示字元 "> " */
                vga_putc('\b');
                line_len--;
            }
        } else if (c == '\n') {
            kprintf("\n  (%d chars, uptime %lu ticks)\n> ", line_len, timer_ticks());
            line_len = 0;
        } else {
            vga_putc(c);
            line_len++;
        }
    }
}
