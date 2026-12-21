/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 11 章：Shell。
 * 核心初始化完所有子系統後，載入使用者程式 shell 並切換到 ring 3 執行。
 * 之後核心只在中斷與系統呼叫時才會執行。
 */
#include "vga.h"
#include "kprintf.h"
#include "gdt.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "pmm.h"
#include "user.h"
#include "x86.h"

extern const char user_program_start[], user_program_end[];  /* user_program.asm */

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 11: Shell\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("==========================\n");

    gdt_init();
    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    pmm_init();
    sti();

    kprintf("[kernel] Starting shell (%ld bytes) in user mode...\n\n",
            (long)(user_program_end - user_program_start));
    user_run(user_program_start, user_program_end - user_program_start);

    for (;;)
        hlt();
}
