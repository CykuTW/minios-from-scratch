/*
 * user.c —— 載入並執行使用者程式
 * ---------------------------------------------------------------------------
 * 步驟：
 *   1. 向 PMM 要實體頁框，用 paging_map_page() 對應到使用者虛擬位址，
 *      並設定 PTE_USER，讓 ring 3 可以存取（核心的頁面沒有這個位元，ring 3 碰不到）
 *   2. 把程式的二進位內容複製到 USER_BASE
 *   3. 用 iretq「假裝從中斷返回」到 ring 3（見 usermode.asm）
 */
#include "user.h"
#include "paging.h"
#include "pmm.h"
#include "string.h"
#include "kprintf.h"
#include "x86.h"

extern void enter_user_mode(uint64_t entry, uint64_t user_stack);   /* usermode.asm */

/* 對應 [virt, virt + pages * 4KB) 到新分配的實體頁框 */
static void map_user_pages(uint64_t virt, int pages)
{
    for (int i = 0; i < pages; i++) {
        uint64_t phys = pmm_alloc_page();
        paging_map_page(virt + (uint64_t)i * PAGE_SIZE, phys, PTE_WRITE | PTE_USER);
    }
}

void user_run(const void *program, uint64_t size)
{
    if (size > USER_CODE_PAGES * PAGE_SIZE) {
        kprintf("[user] program too large!\n");
        return;
    }

    map_user_pages(USER_BASE, USER_CODE_PAGES);
    map_user_pages(USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE, USER_STACK_PAGES);

    /* 核心（ring 0）可以存取設有 USER 位元的頁面，所以能直接複製過去 */
    memcpy((void *)USER_BASE, program, size);

    kprintf("[user] Jumping to ring 3 at %lx...\n\n", USER_BASE);
    enter_user_mode(USER_BASE, USER_STACK_TOP);
}

/* 使用者程式結束（呼叫 exit，或因例外被核心終止） */
void user_exit(int code)
{
    kprintf("\n[kernel] User program exited with code %d. System halted.\n", code);
    for (;;) {
        sti();      /* 讓計時器、鍵盤中斷可以繼續運作 */
        hlt();
    }
}
