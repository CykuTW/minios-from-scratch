/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 6 章：建立 IDT，讓 CPU 例外（exception）有地方處理。
 * 沒有 IDT 時，任何例外都會變成「三重錯誤（triple fault）」導致 CPU 直接重開機，
 * 完全看不出錯在哪裡。
 */
#include "vga.h"
#include "kprintf.h"
#include "idt.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 6: Interrupts (IDT & CPU exceptions)\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("======================================================\n\n");

    idt_init();
    kprintf("[kernel] IDT loaded.\n\n");

    /* 測試 1：中斷點例外，處理完會返回 */
    kprintf("[kernel] Test 1: executing int3...\n");
    __asm__ volatile("int3");
    kprintf("[kernel] Back in kmain after int3.\n\n");

    /* 測試 2：除以零，屬於致命錯誤，處理常式會停機 */
    kprintf("[kernel] Test 2: dividing by zero...\n");
    volatile int zero = 0;          /* volatile：避免編譯器在編譯期就發現除以零 */
    volatile int result = 42 / zero;
    (void)result;

    kprintf("This line should never be printed.\n");
    for (;;)
        hlt();
}
