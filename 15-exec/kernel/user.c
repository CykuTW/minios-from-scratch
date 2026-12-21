/*
 * user.c —— 載入並執行使用者程式
 * ---------------------------------------------------------------------------
 * 步驟：
 *   1. 向 PMM 要實體頁框，用 paging_map_page() 對應到使用者虛擬位址，
 *      並設定 PTE_USER，讓 ring 3 可以存取（核心的頁面沒有這個位元，ring 3 碰不到）
 *   2. 把程式的二進位內容複製到載入位址
 *   3. 用 iretq「假裝從中斷返回」到 ring 3（見 usermode.asm）
 *
 * 第 11 章：shell 結束或當掉時，核心會重新載入並再次執行它。
 *
 * 第 15 章：shell 可以用 exec 系統呼叫執行檔案系統裡的程式，程式結束後回到 shell。
 * 做法類似 DOS 這類「單工」系統：同一時間只有一個程式在跑。
 *
 *     shell ──exec("wc", "readme.txt")──> 核心
 *                                          │ 1. 把 shell 的中斷框架（所有暫存器）存起來
 *                                          │ 2. 從檔案系統讀入程式到 PROG_BASE
 *                                          │ 3. enter_user_mode 跳到程式
 *                                          ▼
 *                                         程式執行 …… exit(0) 或當掉
 *                                          │
 *     shell <──iretq（exec 回傳 0）───── 核心：把存起來的框架放回去，RAX = 結束碼
 *
 * 對 shell 來說，exec 就像一個「執行比較久」的普通系統呼叫。
 */
#include "user.h"
#include "paging.h"
#include "pmm.h"
#include "fs.h"
#include "string.h"
#include "kprintf.h"
#include "x86.h"

/* usermode.asm：RDI = 進入點，RSI = 堆疊，RDX = 傳給程式的參數（放到使用者的 RDI） */
extern void enter_user_mode(uint64_t entry, uint64_t user_stack, uint64_t arg);

/* 對應 [virt, virt + pages * 4KB) 到新分配的實體頁框 */
static void map_user_pages(uint64_t virt, int pages)
{
    for (int i = 0; i < pages; i++) {
        uint64_t phys = pmm_alloc_page();
        paging_map_page(virt + (uint64_t)i * PAGE_SIZE, phys, PTE_WRITE | PTE_USER);
    }
}

/* ---------------------------------------------------------------------------
 * Shell
 * ------------------------------------------------------------------------- */

/* 記住 shell 的二進位，結束後重新執行時要用 */
static const void *shell_program;
static uint64_t shell_size;
static int shell_pages_mapped;

void user_run(const void *program, uint64_t size)
{
    if (size > USER_CODE_PAGES * PAGE_SIZE) {
        kprintf("[user] program too large!\n");
        return;
    }
    shell_program = program;
    shell_size = size;

    /* 頁面只需要對應一次，之後重新執行時沿用 */
    if (!shell_pages_mapped) {
        map_user_pages(USER_BASE, USER_CODE_PAGES);
        map_user_pages(USER_STACK_BOTTOM, USER_STACK_PAGES);
        shell_pages_mapped = 1;
    }

    /*
     * 清空整個使用者空間（上一次執行留下的資料、.bss 都要歸零），再複製程式。
     * 核心（ring 0）可以存取設有 USER 位元的頁面，所以能直接寫入。
     */
    memset((void *)USER_BASE, 0, USER_CODE_PAGES * PAGE_SIZE);
    memset((void *)USER_STACK_BOTTOM, 0, USER_STACK_PAGES * PAGE_SIZE);
    memcpy((void *)USER_BASE, program, size);

    /*
     * 進入 ring 3。注意 user_exit() 是在中斷處理中呼叫 user_run() 的，
     * 那些還沒返回的核心堆疊框架就直接被丟棄了：下次從 ring 3 進入核心時，
     * CPU 會再從 TSS.rsp0（堆疊頂端）重新開始使用核心堆疊。
     */
    enter_user_mode(USER_BASE + EXE_HEADER_SIZE, USER_STACK_TOP, 0);
}

/* ---------------------------------------------------------------------------
 * 從檔案系統執行程式（第 15 章）
 * ------------------------------------------------------------------------- */

static struct interrupt_frame saved_shell_frame;    /* shell 呼叫 exec 時的所有暫存器 */
static int program_running;
static int prog_pages_mapped;

/*
 * 執行檔案系統中的程式。成功時「不會返回」：直接跳到程式執行，
 * 等程式結束時，user_exit() 才讓 shell 的 exec 系統呼叫返回。
 * 失敗時回傳 EXEC_ERR_*。
 */
int64_t user_exec(struct interrupt_frame *frame, const char *name, const char *args)
{
    if (program_running)
        return EXEC_ERR_BUSY;

    /* 1. 在檔案系統中找到檔案，檢查大小 */
    const struct fs_entry *file = fs_find(name);
    if (!file)
        return EXEC_ERR_NOT_FOUND;
    if (file->size < EXE_HEADER_SIZE || file->size > PROG_CODE_PAGES * PAGE_SIZE)
        return EXEC_ERR_NOT_EXEC;

    /* 2. 準備程式的記憶體：頁面只對應一次，每次執行前清空 */
    if (!prog_pages_mapped) {
        map_user_pages(PROG_BASE, PROG_CODE_PAGES);
        map_user_pages(PROG_STACK_BOTTOM, PROG_STACK_PAGES);
        prog_pages_mapped = 1;
    }
    memset((void *)PROG_BASE, 0, PROG_CODE_PAGES * PAGE_SIZE);
    memset((void *)PROG_STACK_BOTTOM, 0, PROG_STACK_PAGES * PAGE_SIZE);

    /* 3. 把整個檔案讀到 PROG_BASE，檢查魔術數字 */
    if (fs_read(file, 0, (void *)PROG_BASE, file->size) != (int64_t)file->size)
        return EXEC_ERR_NOT_EXEC;
    if (memcmp((void *)PROG_BASE, EXE_MAGIC, 4) != 0)
        return EXEC_ERR_NOT_EXEC;

    /* 4. 命令列參數字串放在程式堆疊的最頂端，堆疊從它下面開始長 */
    char *user_args = (char *)(PROG_STACK_TOP - PROG_ARGS_MAX);
    memcpy(user_args, args, strlen(args) + 1);

    /* 5. 保存 shell 的狀態，然後跳到程式（不會返回） */
    saved_shell_frame = *frame;
    program_running = 1;
    enter_user_mode(PROG_BASE + EXE_HEADER_SIZE, (uint64_t)user_args, (uint64_t)user_args);
    return 0;   /* 不會執行到這裡 */
}

/*
 * 使用者程式結束（呼叫 exit，或因例外被核心終止）。
 * frame 是程式進入核心時的中斷框架。
 */
void user_exit(struct interrupt_frame *frame, int code)
{
    if (program_running) {
        /*
         * 程式結束 → 回到 shell：把 shell 呼叫 exec 時的暫存器整份放回框架，
         * 並把結束碼放進 RAX。中斷處理返回時，iretq 就會回到 shell 的 int 0x80 之後，
         * shell 看到的就是「exec 回傳了結束碼」。
         */
        program_running = 0;
        *frame = saved_shell_frame;
        frame->rax = (uint64_t)(int64_t)code;
        return;
    }

    /* shell 本身結束 → 重新執行 shell */
    kprintf("[kernel] Shell exited with code %d. Restarting it...\n\n", code);
    user_run(shell_program, shell_size);
}
