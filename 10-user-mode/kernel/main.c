/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 10 章：使用者模式（ring 3）與系統呼叫。
 * 使用者程式跑在較低的特權等級，不能執行特權指令、不能存取核心記憶體，
 * 只能透過系統呼叫請核心幫忙。這是作業系統「保護」的核心概念。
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
    kprintf("miniOS - Chapter 10: User mode & system calls\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("=============================================\n");

    gdt_init();         /* 要在 idt_init 之前：IDT 會用到新的 KERNEL_CS */
    kprintf("[kernel] GDT with user segments and TSS loaded.\n");
    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    pmm_init();
    sti();

    user_run(user_program_start, user_program_end - user_program_start);

    /* user_run 不會返回 */
    for (;;)
        hlt();
}
