/*
 * process.c —— 行程管理與排程器（scheduler）
 * ---------------------------------------------------------------------------
 * 第 16 章：每個行程有自己的位址空間，但同一時間只有一個行程在跑。
 * 第 17 章：「搶佔式多工（preemptive multitasking）」——
 *           多個行程輪流使用 CPU，每 10 ms（一次計時器中斷）換下一個，
 *           即使行程自己不交出 CPU，也會被計時器中斷「搶」走。
 *
 * 行程狀態變化：
 *
 *        spawn                 排程器選中
 *   ──────────> READY ─────────────────────> RUNNING ──── exit / 當掉 / kill ───> ZOMBIE
 *                 ▲  <───────────────────────  │                                  │
 *                 │     計時器中斷（時間片用完）   │ getchar 沒按鍵、wait、sleep          │ 父行程 wait
 *                 │                             ▼                                  ▼
 *                 └────── 等的事情發生了 ────── BLOCKED                           UNUSED
 *
 * 切換行程的方法（本專案的核心技巧）：
 *   ring 3 的行程一進入核心，CPU 和 isr.asm 就把它所有的暫存器存成堆疊上的
 *   struct interrupt_frame。schedule() 只要：
 *       1. 把這份 frame 複製到目前行程的 PCB
 *       2. 把下一個行程 PCB 中的 frame 複製回堆疊上，並換成它的 CR3
 *   中斷處理返回時，isr_common 還原的就是「下一個行程」的暫存器，iretq 就進入它了。
 *
 * 只有一個核心堆疊：
 *   每次從 ring 3 進入核心都從 TSS.rsp0 開始，處理完就離開，核心堆疊上不會留下
 *   任何行程的狀態。所以「做不完」的系統呼叫（沒有按鍵可讀、子行程還沒結束）
 *   不能在核心裡等，而是：把 RIP 倒退 2 bytes（int 0x80 指令的長度）、
 *   把行程設成 BLOCKED、切換到別的行程。等條件成立，行程回到 READY，
 *   再被排程時就會「重新執行一次 int 0x80」。
 */
#include "process.h"
#include "paging.h"
#include "pmm.h"
#include "fs.h"
#include "gdt.h"
#include "keyboard.h"
#include "timer.h"
#include "string.h"
#include "kprintf.h"
#include "x86.h"

#define INT80_SIZE 2        /* int 0x80 的機器碼 CD 80 */

/* usermode.asm：用 frame 的內容 iretq 進入 ring 3（不會返回） */
extern void enter_user_frame(struct interrupt_frame *frame);

static struct process processes[MAX_PROCESSES];    /* 行程表 */
static struct process *current;                    /* 目前在 CPU 上執行的行程 */
static int next_pid = 1;
static int shell_pid;                              /* 登入 shell，結束時要重新啟動 */

int process_current_pid(void)
{
    return current ? current->pid : 0;
}

static struct process *find_process(int pid)
{
    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (processes[i].state != PROC_UNUSED && processes[i].pid == pid)
            return &processes[i];
    }
    return 0;
}

/* ===========================================================================
 * 建立行程（與第 16 章相同）
 * ========================================================================= */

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

/* 透過實體位址，把檔案內容載入到（還不是目前 CR3 的）新位址空間 */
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
 * spawn 系統呼叫：建立新行程，狀態為 READY，由排程器決定何時開始執行。
 * 回傳新行程的 pid，失敗回傳 EXEC_ERR_*。
 * （注意它不會切換行程：呼叫者繼續執行，新行程在下一次排程時才開始跑。）
 */
int64_t process_spawn(const char *name, const char *args, int flags)
{
    /* 1. 找到並檢查檔案 */
    const struct fs_entry *file = fs_find(name);
    if (!file)
        return EXEC_ERR_NOT_FOUND;
    char magic[4];
    if (file->size < EXE_HEADER_SIZE || file->size > USER_CODE_PAGES * PAGE_SIZE ||
        fs_read(file, 0, magic, 4) != 4 || memcmp(magic, EXE_MAGIC, 4) != 0)
        return EXEC_ERR_NOT_EXEC;

    /* 2. 在行程表中找空位 */
    struct process *p = 0;
    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (processes[i].state == PROC_UNUSED) {
            p = &processes[i];
            break;
        }
    }
    if (!p)
        return EXEC_ERR_NO_PROC;

    /* 3. 建立位址空間、對應記憶體、載入程式 */
    uint64_t pml4 = paging_create_address_space();
    if (!pml4)
        return EXEC_ERR_NO_PROC;
    if (map_user_pages(pml4, USER_BASE, USER_CODE_PAGES) < 0 ||
        map_user_pages(pml4, USER_STACK_BOTTOM, USER_STACK_PAGES) < 0 ||
        load_file(pml4, file) < 0) {
        paging_destroy_address_space(pml4);
        return EXEC_ERR_NO_PROC;
    }

    /* 4. 命令列參數放在堆疊最頂端 */
    uint64_t args_addr = USER_STACK_TOP - USER_ARGS_MAX;
    memcpy((void *)paging_get_phys(pml4, args_addr), args, strlen(args) + 1);

    /* 5. 填寫 PCB：frame 就是「第一次被排程時要載入的暫存器」 */
    memset(p, 0, sizeof(*p));
    p->pid = next_pid++;
    memcpy(p->name, file->name, FS_NAME_MAX);
    p->pml4 = pml4;
    p->parent_pid = (flags & SPAWN_DETACHED) ? 0 : process_current_pid();
    p->frame.rip = USER_BASE + EXE_HEADER_SIZE;
    p->frame.cs = USER_CS;
    p->frame.rflags = 0x202;                        /* IF = 1：才會被計時器中斷搶佔 */
    p->frame.rsp = args_addr;
    p->frame.ss = USER_DS;
    p->frame.rdi = args_addr;                       /* main(const char *args) */
    p->state = PROC_READY;
    return p->pid;
}

/* 開機時啟動第一個行程：從檔案系統載入 shell */
void process_start_shell(void)
{
    int64_t pid = process_spawn("shell", "", SPAWN_DETACHED);
    if (pid < 0) {
        kprintf("[kernel] cannot start 'shell' (error %ld). Is it in the file system?\n", pid);
        for (;;)
            hlt();
    }
    shell_pid = (int)pid;
    current = find_process(shell_pid);
    current->state = PROC_RUNNING;
    write_cr3(current->pml4);
    enter_user_frame(&current->frame);      /* 不會返回 */
}

/* ===========================================================================
 * 排程器
 * ========================================================================= */

/* 檢查 BLOCKED 的行程等的事情是否發生了，是的話改回 READY */
static void wake_up_processes(void)
{
    uint64_t now = timer_ticks();
    int key_ready = keyboard_has_char();

    for (int i = 0; i < MAX_PROCESSES; i++) {
        struct process *p = &processes[i];
        if (p->state != PROC_BLOCKED)
            continue;
        if ((p->waiting_keyboard && key_ready) ||
            (p->wake_tick && now >= p->wake_tick)) {
            p->waiting_keyboard = 0;
            p->wake_tick = 0;
            p->state = PROC_READY;
        }
        /* waiting_pid 由 process_exit() 直接喚醒 */
    }
}

/* 輪流（round-robin）：從目前行程的下一格開始，找第一個 READY 的 */
static struct process *pick_next(void)
{
    int start = current ? (int)(current - processes) + 1 : 0;
    for (int n = 0; n < MAX_PROCESSES; n++) {
        struct process *p = &processes[(start + n) % MAX_PROCESSES];
        if (p->state == PROC_READY)
            return p;
    }
    return 0;
}

/*
 * 切換到下一個行程。frame 是目前中斷堆疊上的框架（屬於 current）。
 * 呼叫時機：計時器中斷搶佔、目前行程 BLOCKED、目前行程結束。
 */
void schedule(struct interrupt_frame *frame)
{
    /* 1. 保存目前行程的暫存器（已結束的行程就不用了） */
    if (current && (current->state == PROC_RUNNING || current->state == PROC_BLOCKED)) {
        current->frame = *frame;
        if (current->state == PROC_RUNNING)
            current->state = PROC_READY;        /* 時間片用完，回到隊伍裡 */
    }

    /* 2. 選下一個。全部都在等的話就閒置：開中斷睡覺，等計時器或鍵盤中斷 */
    struct process *next;
    for (;;) {
        wake_up_processes();
        next = pick_next();
        if (next)
            break;
        sti();      /* 中斷在核心中發生時不會排程（見 idt.c），只會更新 ticks / 鍵盤緩衝區 */
        hlt();
        cli();
    }

    /* 3. 切換：換 CR3、把它的暫存器放到堆疊上，iretq 就會進入它 */
    current = next;
    current->state = PROC_RUNNING;
    write_cr3(current->pml4);
    *frame = current->frame;
}

/*
 * 讓目前行程進入 BLOCKED 並切換出去。
 * restart_syscall = 1：醒來後要重新執行同一個系統呼叫（RIP 倒退到 int 0x80）。
 */
void process_block(struct interrupt_frame *frame, int restart_syscall)
{
    if (restart_syscall)
        frame->rip -= INT80_SIZE;
    current->state = PROC_BLOCKED;
    schedule(frame);
}

/* ===========================================================================
 * 需要等待的系統呼叫
 * ========================================================================= */

/* getchar：有按鍵就回傳字元；沒有就 BLOCKED，醒來後重新執行 getchar */
int process_wait_keyboard(struct interrupt_frame *frame)
{
    int c = keyboard_read_char();
    if (c >= 0)
        return c;
    current->waiting_keyboard = 1;
    process_block(frame, 1);
    return -1;      /* frame 已經換成別的行程，呼叫者不可再修改它 */
}

/* sleep：睡 ticks 個 tick。醒來後「不」重新執行，直接回傳 0 */
void process_sleep(struct interrupt_frame *frame, uint64_t ticks)
{
    current->wake_tick = timer_ticks() + (ticks ? ticks : 1);
    frame->rax = 0;
    process_block(frame, 0);
}

/*
 * wait：等待子行程 pid 結束，回傳它的結束碼。
 *   子行程已是 ZOMBIE → 取走結束碼、回收它的 PCB
 *   子行程還在執行   → BLOCKED，子行程結束時被喚醒，再執行一次 wait
 * 回傳 -1 代表 pid 不是自己的子行程；回傳 1 代表已經切換出去（呼叫者不可再修改 frame）。
 */
int64_t process_wait(struct interrupt_frame *frame, int pid)
{
    struct process *child = find_process(pid);
    if (!child || child->parent_pid != current->pid)
        return -1;

    if (child->state == PROC_ZOMBIE) {
        int code = child->exit_code;
        child->state = PROC_UNUSED;
        frame->rax = (uint64_t)(int64_t)code;
        return 0;
    }

    current->waiting_pid = pid;
    process_block(frame, 1);
    return 1;
}

/* ===========================================================================
 * 行程結束
 * ========================================================================= */

/*
 * 終止行程 p：釋放位址空間，變成 ZOMBIE 讓父行程取結束碼；
 * 沒有父行程（背景行程、父行程已結束）就直接回收。
 */
static void terminate(struct process *p, int code)
{
    /* 不能拆掉正在使用的分頁表：若 p 是目前的位址空間，先換成核心的 */
    if ((read_cr3() & ~0xFFFULL) == p->pml4)
        write_cr3(KERNEL_PML4);
    paging_destroy_address_space(p->pml4);

    /* 它的子行程變成孤兒：沒有人會 wait 它們了 */
    for (int i = 0; i < MAX_PROCESSES; i++) {
        struct process *c = &processes[i];
        if (c->state != PROC_UNUSED && c->parent_pid == p->pid) {
            c->parent_pid = 0;
            if (c->state == PROC_ZOMBIE)
                c->state = PROC_UNUSED;
        }
    }

    struct process *parent = p->parent_pid ? find_process(p->parent_pid) : 0;
    if (parent) {
        p->state = PROC_ZOMBIE;
        p->exit_code = code;
        if (parent->state == PROC_BLOCKED && parent->waiting_pid == p->pid) {
            parent->waiting_pid = 0;
            parent->state = PROC_READY;     /* 父行程會重新執行 wait，取走結束碼 */
        }
    } else {
        p->state = PROC_UNUSED;
        if (p->pid != shell_pid)
            kprintf("[%d %s finished, exit code %d]\n", p->pid, p->name, code);
    }

    /* 登入 shell 結束了：再開一個 */
    if (p->pid == shell_pid) {
        kprintf("[kernel] Shell exited with code %d. Restarting it...\n\n", code);
        shell_pid = (int)process_spawn("shell", "", SPAWN_DETACHED);
    }
}

/* exit 系統呼叫，或行程發生例外：結束目前行程並切換到下一個 */
void process_exit(struct interrupt_frame *frame, int code)
{
    terminate(current, code);
    schedule(frame);
}

/* kill 系統呼叫：終止另一個行程（不能 kill 自己，自己請用 exit） */
int process_kill(int pid)
{
    struct process *p = find_process(pid);
    if (!p || p == current || p->state == PROC_ZOMBIE)
        return -1;
    terminate(p, -9);
    return 0;
}

/* ps 系統呼叫：第 index 個使用中的行程，沒有了回傳 -1 */
int process_info(int index, struct proc_info *info)
{
    for (int i = 0; i < MAX_PROCESSES; i++) {
        struct process *p = &processes[i];
        if (p->state == PROC_UNUSED)
            continue;
        if (index-- == 0) {
            info->pid = p->pid;
            info->parent_pid = p->parent_pid;
            info->state = p->state;
            memcpy(info->name, p->name, FS_NAME_MAX);
            return 0;
        }
    }
    return -1;
}
