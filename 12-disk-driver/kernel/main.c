/*
 * main.c —— 核心主程式
 * ---------------------------------------------------------------------------
 * 第 12 章：ATA 硬碟驅動。
 * 核心不再依賴 BIOS，自己就能讀取磁碟。開機時先做一個簡單的自我測試，
 * shell 也多了 disk 命令可以查看任意磁區。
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
#include "ata.h"
#include "x86.h"

extern const char user_program_start[], user_program_end[];  /* user_program.asm */

/* 磁碟自我測試用的磁區（Makefile 把 data/sector128.txt 放在這裡） */
#define TEST_LBA 128

static uint8_t sector_buf[SECTOR_SIZE];

static void disk_self_test(void)
{
    /* 1. 讀 LBA 0（開機磁區），檢查最後兩個位元組是否為開機簽章 55 AA */
    if (ata_read_sector(0, sector_buf) < 0) {
        kprintf("[ata] read LBA 0 failed!\n");
        return;
    }
    kprintf("[ata] LBA 0 (boot sector) signature: %02x %02x %s\n",
            sector_buf[510], sector_buf[511],
            (sector_buf[510] == 0x55 && sector_buf[511] == 0xAA) ? "-> OK" : "-> BAD");

    /* 2. 讀測試磁區，把內容當成字串印出來 */
    if (ata_read_sector(TEST_LBA, sector_buf) < 0) {
        kprintf("[ata] read LBA %d failed!\n", TEST_LBA);
        return;
    }
    sector_buf[SECTOR_SIZE - 1] = '\0';     /* 確保字串一定有結尾 */
    kprintf("[ata] LBA %d says: %s", TEST_LBA, (char *)sector_buf);
}

void kmain(void)
{
    vga_clear();
    vga_set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    kprintf("miniOS - Chapter 12: ATA disk driver\n");
    vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
    kprintf("====================================\n");

    gdt_init();
    idt_init();
    pic_init();
    timer_init();
    keyboard_init();
    pmm_init();
    sti();

    disk_self_test();

    kprintf("[kernel] Starting shell (%ld bytes) in user mode...\n\n",
            (long)(user_program_end - user_program_start));
    user_run(user_program_start, user_program_end - user_program_start);

    for (;;)
        hlt();
}
