/*
 * paging.c —— 虛擬記憶體：建立「虛擬位址 → 實體位址」的對應
 * ---------------------------------------------------------------------------
 * x86-64 的 4 層分頁：一個 48 位元的虛擬位址被切成 5 段
 *
 *   47      39 38      30 29      21 20      12 11         0
 *  +----------+----------+----------+----------+------------+
 *  | PML4 idx | PDPT idx |  PD idx  |  PT idx  | 頁內 offset |
 *  +----------+----------+----------+----------+------------+
 *     9 bits     9 bits     9 bits     9 bits     12 bits
 *
 * CPU 從 CR3 指向的 PML4 開始，用每一段當索引一層層往下查，
 * 最後在 PT（Page Table）中找到 4 KB 頁框的實體位址，再加上 offset。
 * 每張表都是 4 KB、512 個 8-byte 表項；表項 = 下一層的實體位址 | 旗標。
 *
 * loader 已經用 2 MB 大分頁恆等映射了前 1 GB（PML4[0] → PDPT[0] → PD）。
 * 這裡的 paging_map_page() 可以把任意虛擬位址（4 KB 為單位）對應到任意實體頁框，
 * 缺少的中間層表格就向 PMM 要一頁來建立。
 *
 * 限制：不可對應到 0 ~ 1 GB 的虛擬位址，那裡已經是 2 MB 大分頁（沒有 PT 這一層）。
 */
#include "paging.h"
#include "pmm.h"
#include "kprintf.h"
#include "x86.h"

#define ADDR_MASK 0x000FFFFFFFFFF000ULL     /* 表項中實體位址所在的位元 */

/*
 * 取得 table[index] 指向的下一層表格；不存在就建立一張新的。
 * 若要對應的是使用者頁面，中間每一層也都要設 USER 位元（CPU 會逐層檢查權限）。
 */
static uint64_t *get_next_table(uint64_t *table, int index, uint64_t flags)
{
    if (!(table[index] & PTE_PRESENT)) {
        uint64_t new_table = pmm_alloc_page();   /* 已清零 = 512 個不存在的表項 */
        if (!new_table) {
            kprintf("[paging] out of memory!\n");
            for (;;) hlt();
        }
        table[index] = new_table | PTE_PRESENT | PTE_WRITE;
    }
    if (table[index] & PTE_HUGE) {
        kprintf("[paging] cannot map inside a 2 MB huge page!\n");
        for (;;) hlt();
    }
    table[index] |= flags & PTE_USER;

    /* 表格位於 1 GB 以內，恆等映射下實體位址可直接當指標 */
    return (uint64_t *)(table[index] & ADDR_MASK);
}

void paging_map_page(uint64_t virt, uint64_t phys, uint64_t flags)
{
    int pml4_i = (virt >> 39) & 0x1FF;
    int pdpt_i = (virt >> 30) & 0x1FF;
    int pd_i   = (virt >> 21) & 0x1FF;
    int pt_i   = (virt >> 12) & 0x1FF;

    uint64_t *pml4 = (uint64_t *)(read_cr3() & ADDR_MASK);
    uint64_t *pdpt = get_next_table(pml4, pml4_i, flags);
    uint64_t *pd   = get_next_table(pdpt, pdpt_i, flags);
    uint64_t *pt   = get_next_table(pd, pd_i, flags);

    pt[pt_i] = (phys & ADDR_MASK) | flags | PTE_PRESENT;
    invlpg(virt);   /* 清掉 TLB 中可能存在的舊對應 */
}
