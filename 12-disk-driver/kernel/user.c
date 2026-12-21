/*
 * user.c —— 載入並執行使用者程式
 * ---------------------------------------------------------------------------
 * 步驟：
 *   1. 向 PMM 要實體頁框，用 paging_map_page() 對應到使用者虛擬位址，
 *      並設定 PTE_USER，讓 ring 3 可以存取（核心的頁面沒有這個位元，ring 3 碰不到）
 *   2. 把程式的二進位內容複製到 USER_BASE
 *   3. 用 iretq「假裝從中斷返回」到 ring 3（見 usermode.asm）
 *
 * 第 11 章：使用者程式（shell）結束或當掉時，核心會重新載入並再次執行它，
 * 所以 shell 永遠不會消失 —— 就像真正的作業系統會重新開一個登入 shell。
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

/* 記住目前的程式，結束後重新執行時要用 */
static const void *current_program;
static uint64_t current_size;
static int pages_mapped;

void user_run(const void *program, uint64_t size)
{
    if (size > USER_CODE_PAGES * PAGE_SIZE) {
        kprintf("[user] program too large!\n");
        return;
    }
    current_program = program;
    current_size = size;

    /* 頁面只需要對應一次，之後重新執行時沿用 */
    if (!pages_mapped) {
        map_user_pages(USER_BASE, USER_CODE_PAGES);
        map_user_pages(USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE, USER_STACK_PAGES);
        pages_mapped = 1;
    }

    /*
     * 清空整個使用者空間（上一次執行留下的資料、.bss 都要歸零），再複製程式。
     * 核心（ring 0）可以存取設有 USER 位元的頁面，所以能直接寫入。
     */
    memset((void *)USER_BASE, 0, USER_CODE_PAGES * PAGE_SIZE);
    memset((void *)(USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE), 0, USER_STACK_PAGES * PAGE_SIZE);
    memcpy((void *)USER_BASE, program, size);

    /*
     * 進入 ring 3。注意 user_exit() 是在中斷處理中呼叫 user_run() 的，
     * 那些還沒返回的核心堆疊框架就直接被丟棄了：下次從 ring 3 進入核心時，
     * CPU 會再從 TSS.rsp0（堆疊頂端）重新開始使用核心堆疊。
     */
    enter_user_mode(USER_BASE, USER_STACK_TOP);
}

/* 使用者程式結束（呼叫 exit，或因例外被核心終止）：重新執行它 */
void user_exit(int code)
{
    kprintf("[kernel] User program exited with code %d. Restarting it...\n\n", code);
    user_run(current_program, current_size);
}
