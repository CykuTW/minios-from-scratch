/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 16 章：行程與獨立的位址空間。
 * 每個行程都有自己的分頁表；連 shell 也改成從檔案系統載入，成為第一個行程。
 */
#include "vga.h"
#include "kprintf.h"
#include "gdt.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "pmm.h"
#include "process.h"
#include "fs.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 16: Processes & address spaces\n");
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

    kprintf("[kernel] Loading 'shell' from the file system as the first process...\n\n");
    process_start_shell();

    for (;;)
        hlt();
}
