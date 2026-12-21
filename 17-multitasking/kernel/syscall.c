/*
 * syscall.c —— 系統呼叫（System Call）
 * ---------------------------------------------------------------------------
 * 使用者程式（ring 3）不能直接碰硬體，也不能存取核心記憶體。
 * 需要作業系統服務時，它執行 int 0x80 主動「陷入（trap）」核心：
 *
 *   ring 3: mov rax, 編號 / 參數放 rdi, rsi, rdx / int 0x80
 *        ↓  CPU 透過 IDT 第 0x80 項（DPL = 3 才允許 ring 3 觸發）
 *           並從 TSS.rsp0 換到核心堆疊
 *   ring 0: isr128 → interrupt_handler → syscall_handler
 *           結果寫回 frame->rax
 *        ↓  iretq
 *   ring 3: rax = 回傳值，繼續執行
 *
 * 呼叫慣例（本專案自訂，參考 Linux）：
 *   RAX = 系統呼叫編號，RDI / RSI / RDX / R10 = 參數 1 / 2 / 3 / 4，RAX = 回傳值
 */
#include "syscall.h"
#include "process.h"
#include "vga.h"
#include "string.h"
#include "keyboard.h"
#include "timer.h"
#include "pmm.h"
#include "ata.h"
#include "fs.h"
#include "x86.h"

/* [addr, addr + len) 是否完整落在 [start, end) 之內（寫法避免加法溢位） */
static int in_region(uint64_t addr, uint64_t len, uint64_t start, uint64_t end)
{
    return addr >= start && addr <= end && len <= end - addr;
}

/*
 * 檢查使用者傳來的指標是否落在「已對應」的使用者記憶體內（程式區或堆疊區）。
 * 這一步非常重要：
 * 第 16 章起每個行程都有相同的配置，而且系統呼叫執行時 CR3 就是呼叫者的位址空間，
 * 所以這裡檢查的就是「呼叫者自己的」記憶體。
 *   - 若不檢查，使用者程式可以叫核心幫它讀寫核心記憶體！
 *   - 若只檢查大範圍，指標落在中間沒對應的空洞時，核心自己存取會發生分頁錯誤，
 *     而核心的例外會讓整個系統停機 —— 使用者程式就能弄垮核心。
 */
static int user_range_ok(uint64_t addr, uint64_t len)
{
    return in_region(addr, len, USER_BASE, USER_CODE_END) ||
           in_region(addr, len, USER_STACK_BOTTOM, USER_STACK_TOP);
}

static int64_t sys_write(const char *buf, uint64_t len)
{
    if (!user_range_ok((uint64_t)buf, len))
        return -1;
    for (uint64_t i = 0; i < len; i++)
        vga_putc(buf[i]);
    return (int64_t)len;
}

/* 讀取一個磁區到使用者的緩衝區（核心可以直接寫入使用者頁面） */
static int64_t sys_disk_read(uint64_t lba, void *buf)
{
    if (!user_range_ok((uint64_t)buf, SECTOR_SIZE))
        return -1;
    return ata_read_sector((uint32_t)lba, buf);
}

/*
 * 把使用者傳來的字串複製到核心的緩衝區（最多 max bytes，含結尾 '\0'）。
 * 逐字檢查位址是否在使用者空間內，並限制長度，避免讀到核心記憶體或讀不停。
 */
static int copy_string_from_user(const char *user_str, char *dst, int max)
{
    for (int i = 0; i < max; i++) {
        if (!user_range_ok((uint64_t)(user_str + i), 1))
            return -1;
        dst[i] = user_str[i];
        if (dst[i] == '\0')
            return 0;
    }
    return -1;      /* 太長 */
}

static int copy_name_from_user(const char *user_name, char *name)
{
    return copy_string_from_user(user_name, name, FS_NAME_MAX);
}

static int64_t sys_file_list(uint64_t index, struct file_info *info)
{
    if (!user_range_ok((uint64_t)info, sizeof(*info)))
        return -1;
    const struct fs_entry *file = fs_get((uint32_t)index);
    if (!file)
        return -1;
    memcpy(info->name, file->name, FS_NAME_MAX);
    info->size = file->size;
    return 0;
}

static int64_t sys_file_read(const char *user_name, uint64_t offset, void *buf, uint64_t len)
{
    char name[FS_NAME_MAX];
    if (copy_name_from_user(user_name, name) < 0 || !user_range_ok((uint64_t)buf, len))
        return -1;
    const struct fs_entry *file = fs_find(name);
    if (!file)
        return -1;
    return fs_read(file, (uint32_t)offset, buf, (uint32_t)len);
}

static int64_t sys_file_write(const char *user_name, const void *buf, uint64_t len)
{
    char name[FS_NAME_MAX];
    if (copy_name_from_user(user_name, name) < 0 || !user_range_ok((uint64_t)buf, len))
        return -1;
    return fs_write(name, buf, (uint32_t)len);
}

static int64_t sys_file_delete(const char *user_name)
{
    char name[FS_NAME_MAX];
    if (copy_name_from_user(user_name, name) < 0)
        return -1;
    return fs_delete(name);
}

/* 先把檔名與參數從呼叫者的記憶體複製到核心，再建立新行程 */
static int64_t sys_spawn(const char *user_name, const char *user_args, uint64_t flags)
{
    char name[FS_NAME_MAX];
    char args[USER_ARGS_MAX];
    if (copy_name_from_user(user_name, name) < 0)
        return EXEC_ERR_NOT_FOUND;
    if (copy_string_from_user(user_args, args, USER_ARGS_MAX) < 0)
        args[0] = '\0';
    return process_spawn(name, args, (int)flags);
}

static int64_t sys_ps(uint64_t index, struct proc_info *info)
{
    if (!user_range_ok((uint64_t)info, sizeof(*info)))
        return -1;
    return process_info((int)index, info);
}

/*
 * 重新開機：請鍵盤控制器（8042）拉一下 CPU 的 RESET 線。
 * 這是 PC 上最古老也最簡單的重開機方法。
 */
static void sys_reboot(void)
{
    while (inb(0x64) & 0x02)    /* 等待控制器的輸入緩衝區清空 */
        ;
    outb(0x64, 0xFE);           /* 0xFE = 脈衝 RESET 線 */
    for (;;)
        hlt();
}

void syscall_handler(struct interrupt_frame *frame)
{
    int64_t ret = -1;

    switch (frame->rax) {
    /*
     * 注意：會切換行程的系統呼叫（exit、sleep、等不到按鍵的 getchar、等不到子行程的 wait），
     * 執行完時 frame 已經是「另一個行程」的暫存器了，絕對不能再寫 frame->rax，
     * 所以直接 return。
     */
    case SYS_EXIT:
        process_exit(frame, (int)frame->rdi);
        return;
    case SYS_WRITE:
        ret = sys_write((const char *)frame->rdi, frame->rsi);
        break;
    case SYS_GETCHAR:
        ret = process_wait_keyboard(frame);
        if (ret < 0)
            return;     /* 沒有按鍵：已 BLOCKED 並切換到別的行程 */
        break;
    case SYS_CLEAR:
        vga_clear();
        ret = 0;
        break;
    case SYS_UPTIME:
        ret = (int64_t)timer_ticks();
        break;
    case SYS_MEMINFO:
        ret = (int64_t)pmm_free_pages();
        break;
    case SYS_REBOOT:
        sys_reboot();
        break;
    case SYS_DISK_READ:
        ret = sys_disk_read(frame->rdi, (void *)frame->rsi);
        break;
    case SYS_FILE_LIST:
        ret = sys_file_list(frame->rdi, (struct file_info *)frame->rsi);
        break;
    case SYS_FILE_READ:
        ret = sys_file_read((const char *)frame->rdi, frame->rsi, (void *)frame->rdx, frame->r10);
        break;
    case SYS_FILE_WRITE:
        ret = sys_file_write((const char *)frame->rdi, (const void *)frame->rsi, frame->rdx);
        break;
    case SYS_FILE_DELETE:
        ret = sys_file_delete((const char *)frame->rdi);
        break;
    case SYS_SPAWN:
        ret = sys_spawn((const char *)frame->rdi, (const char *)frame->rsi, frame->rdx);
        break;
    case SYS_GETPID:
        ret = process_current_pid();
        break;
    case SYS_WAIT:
        ret = process_wait(frame, (int)frame->rdi);
        if (ret >= 0)
            return;     /* 0：RAX 已設為結束碼；1：已 BLOCKED 並切換出去 */
        break;
    case SYS_SLEEP:
        process_sleep(frame, frame->rdi);
        return;
    case SYS_PS:
        ret = sys_ps(frame->rdi, (struct proc_info *)frame->rsi);
        break;
    case SYS_KILL:
        ret = process_kill((int)frame->rdi);
        break;
    default:
        break;      /* 不認得的系統呼叫編號，回傳 -1 */
    }

    frame->rax = (uint64_t)ret;     /* iretq 回到使用者程式後，RAX 就是回傳值 */
}
