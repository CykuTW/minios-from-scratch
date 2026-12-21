/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 15 章：執行檔案系統中的程式。
 * shell 用 exec 系統呼叫請核心從 miniFS 載入程式並執行，程式結束後回到 shell。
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
#include "fs.h"
#include "x86.h"

extern const char user_program_start[], user_program_end[];  /* user_program.asm */

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 15: Running programs from disk\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("===============================================\n");

    gdt_init();
    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    pmm_init();
    sti();

    fs_init();

    kprintf("[kernel] Starting shell (%ld bytes) in user mode...\n\n",
            (long)(user_program_end - user_program_start));
    user_run(user_program_start, user_program_end - user_program_start);

    for (;;)
        hlt();
}
