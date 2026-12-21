/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 14 章：可寫入的檔案系統。
 * ATA 驅動多了寫入功能，miniFS 可以建立、覆寫、刪除檔案，
 * 資料寫回磁碟映像檔，重新開機後仍然存在。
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
    kprintf("miniOS - Chapter 14: Writable file system\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("=========================================\n");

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
