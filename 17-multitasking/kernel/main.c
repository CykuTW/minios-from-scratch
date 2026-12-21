/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 17 章：搶佔式多工。
 * 多個行程輪流使用 CPU，計時器每 10 ms 觸發一次排程；shell 可以把程式放到背景執行。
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
    kprintf("miniOS - Chapter 17: Preemptive multitasking\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("============================================\n");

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
