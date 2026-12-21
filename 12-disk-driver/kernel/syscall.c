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
 *   RAX = 系統呼叫編號，RDI / RSI / RDX = 參數 1 / 2 / 3，RAX = 回傳值
 */
#include "syscall.h"
#include "user.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "pmm.h"
#include "ata.h"
#include "x86.h"

/* [addr, addr + len) 是否完整落在 [start, end) 之內（寫法避免加法溢位） */
static int in_region(uint64_t addr, uint64_t len, uint64_t start, uint64_t end)
{
    return addr >= start && addr <= end && len <= end - addr;
}

/*
 * 檢查使用者傳來的指標是否落在「已對應」的使用者記憶體內（程式區或堆疊區）。
 * 這一步非常重要：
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
    case SYS_EXIT:
        user_exit((int)frame->rdi);
        break;
    case SYS_WRITE:
        ret = sys_write((const char *)frame->rdi, frame->rsi);
        break;
    case SYS_GETCHAR:
        /* 系統呼叫進來時中斷是關著的（中斷閘），keyboard_getchar 會 sti 後休眠等待 */
        ret = keyboard_getchar();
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
    default:
        break;      /* 不認得的系統呼叫編號，回傳 -1 */
    }

    frame->rax = (uint64_t)ret;     /* iretq 回到使用者程式後，RAX 就是回傳值 */
}
