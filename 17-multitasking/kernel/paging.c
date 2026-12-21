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
 * 第 16 章：每個行程有自己的一套分頁表（自己的「位址空間」）。
 * 切換行程時只要把 CR3 換成該行程的 PML4，同一個虛擬位址就會對應到不同的實體記憶體。
 *
 * 每個位址空間的結構：
 *
 *   PML4 (每個行程一張)
 *    └─[0]─> PDPT (每個行程一張)
 *             ├─[0]─> 核心的 PD（loader 建立，2 MB 大分頁，0 ~ 1 GB 恆等映射）← 所有行程共用
 *             └─[1]─> 行程自己的 PD ─> PT ─> 使用者頁框（0x40000000 起）
 *
 * 核心的部分大家共用，所以不管目前 CR3 是哪個行程，核心程式碼都能照常執行；
 * 核心的頁面沒有 USER 位元，ring 3 仍然碰不到。
 *
 * 限制：不可對應 0 ~ 1 GB 的虛擬位址，那裡是共用的 2 MB 大分頁（沒有 PT 這一層）。
 */
#include "paging.h"
#include "pmm.h"
#include "kprintf.h"
#include "x86.h"

#define ADDR_MASK 0x000FFFFFFFFFF000ULL     /* 表項中實體位址所在的位元 */

/* 分頁表都在 1 GB 以內，恆等映射下實體位址可直接當指標 */
static inline uint64_t *table_at(uint64_t entry)
{
    return (uint64_t *)(entry & ADDR_MASK);
}

/*
 * 建立新的位址空間：一張 PML4、一張 PDPT，並共用核心的 0 ~ 1 GB 對應。
 * 回傳 PML4 的實體位址（也就是要放進 CR3 的值），失敗回傳 0。
 */
uint64_t paging_create_address_space(void)
{
    uint64_t pml4 = pmm_alloc_page();
    uint64_t pdpt = pmm_alloc_page();
    if (!pml4 || !pdpt)
        return 0;

    uint64_t *kernel_pdpt = table_at(((uint64_t *)KERNEL_PML4)[0]);
    table_at(pdpt)[0] = kernel_pdpt[0];                          /* 共用核心的 PD */
    table_at(pml4)[0] = pdpt | PTE_PRESENT | PTE_WRITE | PTE_USER;
    return pml4;
}

/*
 * 釋放位址空間：所有使用者頁框，以及行程自己的 PT、PD、PDPT、PML4。
 * 注意 PDPT[0] 是共用的核心 PD，絕對不能釋放。
 * 呼叫前 CR3 不可以指向這個位址空間（否則等於拆掉腳下正在用的表格）。
 */
void paging_destroy_address_space(uint64_t pml4_phys)
{
    uint64_t *pml4 = table_at(pml4_phys);
    uint64_t *pdpt = table_at(pml4[0]);

    for (int i = 1; i < 512; i++) {                 /* 從 1 開始：跳過核心的 PD */
        if (!(pdpt[i] & PTE_PRESENT))
            continue;
        uint64_t *pd = table_at(pdpt[i]);
        for (int j = 0; j < 512; j++) {
            if (!(pd[j] & PTE_PRESENT))
                continue;
            uint64_t *pt = table_at(pd[j]);
            for (int k = 0; k < 512; k++) {
                if (pt[k] & PTE_PRESENT)
                    pmm_free_page(pt[k] & ADDR_MASK);   /* 使用者頁框 */
            }
            pmm_free_page(pd[j] & ADDR_MASK);           /* PT */
        }
        pmm_free_page(pdpt[i] & ADDR_MASK);             /* PD */
    }
    pmm_free_page(pml4[0] & ADDR_MASK);                 /* PDPT */
    pmm_free_page(pml4_phys);                           /* PML4 */
}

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
    return table_at(table[index]);
}

/* 在 pml4_phys 這個位址空間中，把 virt 對應到 phys */
void paging_map_page(uint64_t pml4_phys, uint64_t virt, uint64_t phys, uint64_t flags)
{
    int pml4_i = (virt >> 39) & 0x1FF;
    int pdpt_i = (virt >> 30) & 0x1FF;
    int pd_i   = (virt >> 21) & 0x1FF;
    int pt_i   = (virt >> 12) & 0x1FF;

    uint64_t *pml4 = table_at(pml4_phys);
    uint64_t *pdpt = get_next_table(pml4, pml4_i, flags);
    uint64_t *pd   = get_next_table(pdpt, pdpt_i, flags);
    uint64_t *pt   = get_next_table(pd, pd_i, flags);

    pt[pt_i] = (phys & ADDR_MASK) | flags | PTE_PRESENT;
    if ((read_cr3() & ADDR_MASK) == pml4_phys)
        invlpg(virt);   /* 改的是目前使用中的位址空間，才需要清掉 TLB 中的舊對應 */
}

/*
 * 查詢 virt 在 pml4_phys 位址空間中對應到的實體位址（沒有對應回傳 0）。
 * 核心用它把資料寫進「還不是目前 CR3」的行程記憶體。
 */
uint64_t paging_get_phys(uint64_t pml4_phys, uint64_t virt)
{
    uint64_t entry = table_at(pml4_phys)[(virt >> 39) & 0x1FF];
    int shifts[3] = { 30, 21, 12 };
    for (int level = 0; level < 3; level++) {
        if (!(entry & PTE_PRESENT) || (entry & PTE_HUGE))
            return 0;
        entry = table_at(entry)[(virt >> shifts[level]) & 0x1FF];
    }
    if (!(entry & PTE_PRESENT))
        return 0;
    return (entry & ADDR_MASK) | (virt & 0xFFF);
}
