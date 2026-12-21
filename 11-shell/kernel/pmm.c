/*
 * pmm.c —— 實體記憶體管理（Physical Memory Manager）
 * ---------------------------------------------------------------------------
 * 把實體記憶體切成 4 KB 的「頁框（page frame）」，用「位元圖（bitmap）」記錄
 * 每個頁框是否已被使用：第 N 個 bit 代表實體位址 N * 4096 開始的那一頁。
 *     bit = 1：已使用（或不可用）
 *     bit = 0：空閒
 *
 * 規則（為了簡單）：
 *   - 只管理 1 MB ~ 1 GB 的記憶體。
 *       1 MB 以下放了 BIOS 資料、分頁表、loader、核心、VGA 記憶體……全部視為已用。
 *       1 GB 以上沒有被 loader 的恆等映射涵蓋，核心無法直接存取，先不管。
 *   - 只有 E820 回報為「可用 RAM（type 1）」的區域才標成空閒。
 */
#include "pmm.h"
#include "kprintf.h"
#include "string.h"

#define MANAGED_START 0x100000ULL           /* 1 MB */
#define MANAGED_END   0x40000000ULL         /* 1 GB */
#define MAX_PAGES     (MANAGED_END / PAGE_SIZE)

static uint8_t bitmap[MAX_PAGES / 8];       /* 32 KB，放在 .bss */
static uint64_t free_count;

static inline void bitmap_set(uint64_t page)   { bitmap[page / 8] |=  (1 << (page % 8)); }
static inline void bitmap_clear(uint64_t page) { bitmap[page / 8] &= ~(1 << (page % 8)); }
static inline int  bitmap_test(uint64_t page)  { return bitmap[page / 8] & (1 << (page % 8)); }

static const char *e820_type_name(uint32_t type)
{
    switch (type) {
    case 1:  return "usable";
    case 2:  return "reserved";
    case 3:  return "ACPI reclaimable";
    case 4:  return "ACPI NVS";
    case 5:  return "bad memory";
    default: return "unknown";
    }
}

void pmm_init(void)
{
    uint32_t count = *(uint32_t *)MEMMAP_COUNT_ADDR;
    struct e820_entry *map = (struct e820_entry *)MEMMAP_ENTRIES_ADDR;

    /* 1. 先假設全部都不能用 */
    memset(bitmap, 0xFF, sizeof(bitmap));
    free_count = 0;

    kprintf("[pmm] BIOS E820 memory map (%u entries):\n", count);
    for (uint32_t i = 0; i < count; i++) {
        uint64_t start = map[i].base;
        uint64_t end = map[i].base + map[i].length;
        kprintf("  %016lx - %016lx  %s\n", start, end, e820_type_name(map[i].type));

        if (map[i].type != 1)
            continue;

        /* 2. 把可用區域內、完整落在管理範圍的頁框標成空閒 */
        if (start < MANAGED_START) start = MANAGED_START;
        if (end > MANAGED_END)     end = MANAGED_END;
        start = (start + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);  /* 起點往上對齊 */
        end &= ~(uint64_t)(PAGE_SIZE - 1);                              /* 終點往下對齊 */
        for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
            bitmap_clear(addr / PAGE_SIZE);
            free_count++;
        }
    }
    kprintf("[pmm] %lu free pages (%lu MB)\n", free_count, free_count * PAGE_SIZE / (1024 * 1024));
}

/* 從頭找第一個空閒的頁框（first fit）。簡單但慢，對學習用的 OS 已足夠 */
uint64_t pmm_alloc_page(void)
{
    for (uint64_t page = MANAGED_START / PAGE_SIZE; page < MAX_PAGES; page++) {
        if (!bitmap_test(page)) {
            bitmap_set(page);
            free_count--;
            uint64_t addr = page * PAGE_SIZE;
            memset((void *)addr, 0, PAGE_SIZE);   /* 1 GB 內是恆等映射，實體位址可直接當指標用 */
            return addr;
        }
    }
    return 0;   /* 記憶體用完了 */
}

void pmm_free_page(uint64_t addr)
{
    uint64_t page = addr / PAGE_SIZE;
    if (bitmap_test(page)) {
        bitmap_clear(page);
        free_count++;
    }
}

uint64_t pmm_free_pages(void)
{
    return free_count;
}
