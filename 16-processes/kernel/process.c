/*
 * process.c —— 行程（process）與位址空間
 * ---------------------------------------------------------------------------
 * 「行程」= 一個正在執行的程式 + 它的狀態：
 *   - 自己的位址空間（自己的分頁表，CR3）
 *   - 自己的暫存器（不在 CPU 上執行時，存在 PCB 的 frame 裡）
 *
 * 第 15 章所有程式共用一套分頁表，所以程式必須放在不同位址，而且可以互相改寫記憶體。
 * 本章每個行程都有自己的位址空間：所有程式都連結到同一個位址 0x40000000，
 * 彼此卻完全看不到對方 —— 同一個虛擬位址，在不同行程中對應到不同的實體頁框。
 *
 * 本章仍是「單工」：同一時間只有一個行程在執行。
 *
 *   exec：父行程（例如 shell）→ 建立子行程 → 保存父行程的 frame，父行程進入 WAITING
 *         → 載入子行程的 CR3 與 frame → iretq 進入子行程
 *   exit：釋放子行程的位址空間 → 載入父行程的 CR3 與 frame（RAX = 結束碼）→ 回到父行程
 *
 * 「切換行程」的本質就是：換 CR3 + 換暫存器（frame）。
 */
#include "process.h"
#include "paging.h"
#include "pmm.h"
#include "fs.h"
#include "gdt.h"
#include "string.h"
#include "kprintf.h"
#include "x86.h"

/* usermode.asm：用 frame 的內容 iretq 進入 ring 3（不會返回） */
extern void enter_user_frame(struct interrupt_frame *frame);

static struct process processes[MAX_PROCESSES];    /* 行程表 */
static struct process *current;                    /* 目前在 CPU 上執行的行程 */
static int next_pid = 1;

int process_current_pid(void)
{
    return current ? current->pid : 0;
}

/* 在 pml4 位址空間中，對應 [virt, virt + pages * 4KB) 到新分配的實體頁框 */
static int map_user_pages(uint64_t pml4, uint64_t virt, int pages)
{
    for (int i = 0; i < pages; i++) {
        uint64_t phys = pmm_alloc_page();       /* 已清零，所以 .bss 與堆疊都是 0 */
        if (!phys)
            return -1;
        paging_map_page(pml4, virt + (uint64_t)i * PAGE_SIZE, phys, PTE_WRITE | PTE_USER);
    }
    return 0;
}

/*
 * 把檔案內容載入到新行程的記憶體。
 * 新行程的位址空間還不是目前的 CR3，不能直接寫 0x40000000（那會寫到目前行程！），
 * 所以一頁一頁查出實體位址，透過核心的恆等映射寫進去。
 */
static int load_file(uint64_t pml4, const struct fs_entry *file)
{
    for (uint32_t offset = 0; offset < file->size; offset += PAGE_SIZE) {
        uint64_t phys = paging_get_phys(pml4, USER_BASE + offset);
        uint32_t len = file->size - offset;
        if (len > PAGE_SIZE)
            len = PAGE_SIZE;
        if (fs_read(file, offset, (void *)phys, len) != len)
            return -1;
    }
    return 0;
}

/*
 * 建立行程：配置 PCB、建立位址空間、載入程式、準備好第一次執行時的暫存器。
 * 成功回傳行程，失敗時 *err 設為 EXEC_ERR_* 並回傳 0。
 */
static struct process *process_create(const char *name, const char *args, int *err)
{
    /* 1. 找到並檢查檔案 */
    const struct fs_entry *file = fs_find(name);
    if (!file) {
        *err = EXEC_ERR_NOT_FOUND;
        return 0;
    }
    char magic[4];
    if (file->size < EXE_HEADER_SIZE || file->size > USER_CODE_PAGES * PAGE_SIZE ||
        fs_read(file, 0, magic, 4) != 4 || memcmp(magic, EXE_MAGIC, 4) != 0) {
        *err = EXEC_ERR_NOT_EXEC;
        return 0;
    }

    /* 2. 在行程表中找空位 */
    struct process *p = 0;
    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (processes[i].state == PROC_UNUSED) {
            p = &processes[i];
            break;
        }
    }
    *err = EXEC_ERR_NO_PROC;
    if (!p)
        return 0;

    /* 3. 建立位址空間並對應程式區與堆疊區 */
    uint64_t pml4 = paging_create_address_space();
    if (!pml4)
        return 0;
    if (map_user_pages(pml4, USER_BASE, USER_CODE_PAGES) < 0 ||
        map_user_pages(pml4, USER_STACK_BOTTOM, USER_STACK_PAGES) < 0 ||
        load_file(pml4, file) < 0) {
        paging_destroy_address_space(pml4);
        return 0;
    }

    /* 4. 命令列參數放在堆疊最頂端（同樣透過實體位址寫入） */
    uint64_t args_addr = USER_STACK_TOP - USER_ARGS_MAX;
    char *args_phys = (char *)paging_get_phys(pml4, args_addr);
    memcpy(args_phys, args, strlen(args) + 1);

    /* 5. 填寫 PCB。frame 就是「第一次執行時 iretq 要載入的暫存器」 */
    memset(p, 0, sizeof(*p));
    p->pid = next_pid++;
    memcpy(p->name, file->name, FS_NAME_MAX);
    p->pml4 = pml4;
    p->frame.rip = USER_BASE + EXE_HEADER_SIZE;     /* 跳過標頭，從 _start 開始 */
    p->frame.cs = USER_CS;
    p->frame.rflags = 0x202;                        /* IF = 1 */
    p->frame.rsp = args_addr;                       /* 堆疊從參數下面開始長 */
    p->frame.ss = USER_DS;
    p->frame.rdi = args_addr;                       /* main(const char *args) */
    p->state = PROC_RUNNING;
    return p;
}

/* 開機時啟動第一個行程：從檔案系統載入 shell */
void process_start_shell(void)
{
    int err;
    struct process *p = process_create("shell", "", &err);
    if (!p) {
        kprintf("[kernel] cannot start 'shell' (error %d). Is it in the file system?\n", err);
        for (;;)
            hlt();
    }
    current = p;
    write_cr3(p->pml4);
    enter_user_frame(&p->frame);    /* 不會返回 */
}

/*
 * exec 系統呼叫：建立子行程並切換過去。
 * 成功時「不會在這裡回傳結果」：frame 已被換成子行程的，iretq 會進入子行程；
 * 等子行程結束，process_exit() 才把結束碼放進父行程的 RAX。
 * 失敗時回傳 EXEC_ERR_*，父行程繼續執行。
 */
int64_t process_exec(struct interrupt_frame *frame, const char *name, const char *args)
{
    int err;
    struct process *child = process_create(name, args, &err);
    if (!child)
        return err;

    child->parent = current;
    current->frame = *frame;        /* 保存父行程的暫存器（停在 int 0x80 之後） */
    current->state = PROC_WAITING;

    current = child;                /* 切換到子行程：換 CR3、換 frame */
    write_cr3(child->pml4);
    *frame = child->frame;
    return 0;
}

/*
 * 行程結束（呼叫 exit，或因例外被核心終止）。frame 是它進入核心時的中斷框架。
 */
void process_exit(struct interrupt_frame *frame, int code)
{
    struct process *p = current;
    struct process *parent = p->parent;

    /*
     * 釋放它的位址空間。先把 CR3 換成核心自己的分頁表：
     * 不能一邊用著這套表格，一邊把它拆掉。
     */
    write_cr3(KERNEL_PML4);
    paging_destroy_address_space(p->pml4);
    p->state = PROC_UNUSED;

    if (!parent) {
        /* 沒有父行程的是 shell：重新啟動一個 */
        kprintf("[kernel] Shell exited with code %d. Restarting it...\n\n", code);
        process_start_shell();
    }

    /* 回到父行程：換回它的 CR3 與暫存器，RAX = 子行程的結束碼 */
    current = parent;
    parent->state = PROC_RUNNING;
    write_cr3(parent->pml4);
    *frame = parent->frame;
    frame->rax = (uint64_t)(int64_t)code;
}
