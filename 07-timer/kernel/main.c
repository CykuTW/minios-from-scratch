/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 7 章：硬體中斷。重新設定 PIC，並讓 PIT 計時器每 10 ms 觸發一次中斷。
 */
#include "vga.h"
#include "kprintf.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 7: Hardware interrupts (PIC & PIT timer)\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("==========================================================\n\n");

    idt_init();
    kprintf("[kernel] IDT loaded.\n");
    pic_init();
    kprintf("[kernel] PIC remapped: IRQ 0-15 -> vectors 32-47.\n");
    timer_init();
    kprintf("[kernel] PIT timer set to %d Hz.\n", TIMER_HZ);

    sti();      /* 開啟中斷！從這一刻起，計時器中斷開始進來 */
    kprintf("[kernel] Interrupts enabled.\n\n");

    /*
     * 主迴圈：hlt 讓 CPU 休眠，直到下一個中斷（每 10 ms）把它叫醒。
     * 每經過 1 秒（100 個 tick）印一次。
     */
    uint64_t last_second = 0;
    for (;;) {
        hlt();
        uint64_t seconds = timer_ticks() / TIMER_HZ;
        if (seconds != last_second) {
            last_second = seconds;
            kprintf("[kernel] uptime: %lu s  (ticks = %lu)\n", seconds, timer_ticks());
        }
    }
}
