/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 9 章：記憶體管理。
 *   1. 實體記憶體管理（PMM）：知道有哪些實體記憶體，並以 4 KB 為單位分配/回收
 *   2. 分頁（paging）：把虛擬位址對應到分配來的實體頁框
 */
#include "vga.h"
#include "kprintf.h"
#include "idt.h"
#include "pic.h"
#include "timer.h"
#include "keyboard.h"
#include "pmm.h"
#include "paging.h"
#include "string.h"
#include "x86.h"

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 9: Memory management (PMM & paging)\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("====================================================\n");

    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    sti();

    pmm_init();

    /* --- 測試 1：分配與回收實體頁框 --- */
    uint64_t a = pmm_alloc_page();
    uint64_t b = pmm_alloc_page();
    kprintf("\n[test] alloc a = %lx, b = %lx\n", a, b);
    pmm_free_page(a);
    uint64_t c = pmm_alloc_page();
    kprintf("[test] free a, then alloc c = %lx (reused a)\n", c);

    /* --- 測試 2：把虛擬位址 0x40000000 (1 GB) 對應到實體頁框 b --- */
    uint64_t virt = 0x40000000;
    paging_map_page(virt, b, PTE_WRITE);
    kprintf("[test] mapped virt %lx -> phys %lx\n", virt, b);

    /* 透過虛擬位址寫入，再透過實體位址（恆等映射）讀出，證明兩者是同一塊記憶體 */
    const char *msg = "written via virtual address";
    memcpy((void *)virt, msg, strlen(msg) + 1);
    kprintf("[test] read via physical address: \"%s\"\n", (char *)b);

    /* --- 測試 3：存取沒有對應的位址 → 分頁錯誤（Page Fault） --- */
    kprintf("[test] press any key to access unmapped address 0x50000000...\n");
    keyboard_getchar();
    volatile uint64_t *bad = (uint64_t *)0x50000000;
    *bad = 1;

    for (;;)
        hlt();
}
