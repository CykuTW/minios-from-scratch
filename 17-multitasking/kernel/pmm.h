#ifndef PMM_H
#define PMM_H

#include <stdint.h>

#define PAGE_SIZE 4096

/* loader 存放 E820 記憶體分佈圖的位置（與 boot/loader.asm 一致） */
#define MEMMAP_COUNT_ADDR   0x5000
#define MEMMAP_ENTRIES_ADDR 0x5008

struct e820_entry {
    uint64_t base;
    uint64_t length;
    uint32_t type;          /* 1 = 可用 RAM */
    uint32_t acpi;
} __attribute__((packed));

void pmm_init(void);
uint64_t pmm_alloc_page(void);      /* 回傳 4 KB 實體頁框的位址（已清零），失敗回傳 0 */
void pmm_free_page(uint64_t addr);
uint64_t pmm_free_pages(void);      /* 目前剩餘的頁框數 */

#endif
