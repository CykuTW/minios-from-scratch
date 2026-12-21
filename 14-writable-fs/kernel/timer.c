/*
 * timer.c —— 8253/8254 可程式間隔計時器（PIT）
 * ---------------------------------------------------------------------------
 * PIT 內部有一個固定 1,193,182 Hz 的時脈。設定一個「除數（divisor）」後，
 * 通道 0 每數到該數字就觸發一次 IRQ 0，所以：
 *     中斷頻率 = 1193182 / divisor
 *
 * 計時器中斷是作業系統的「心跳」：計算時間、以及之後做多工排程的基礎。
 *
 * I/O port：0x40 = 通道 0 資料，0x43 = 模式/命令暫存器
 */
#include "timer.h"
#include "idt.h"
#include "pic.h"
#include "x86.h"

#define PIT_FREQUENCY 1193182
#define PIT_CHANNEL0  0x40
#define PIT_COMMAND   0x43

/* volatile：這個變數會在中斷中被修改，告訴編譯器每次都要真的去記憶體讀 */
static volatile uint64_t ticks;

static void timer_handler(struct interrupt_frame *frame)
{
    (void)frame;
    ticks++;
}

void timer_init(void)
{
    uint16_t divisor = PIT_FREQUENCY / TIMER_HZ;

    /*
     * 命令 0x36 = 00 11 011 0
     *   00  : 選擇通道 0
     *   11  : 先寫低位元組、再寫高位元組
     *   011 : 模式 3（方波產生器，週期性觸發）
     *   0   : 二進位計數
     */
    outb(PIT_COMMAND, 0x36);
    outb(PIT_CHANNEL0, divisor & 0xFF);
    outb(PIT_CHANNEL0, divisor >> 8);

    irq_register(0, timer_handler);
    pic_unmask(0);
}

uint64_t timer_ticks(void)
{
    return ticks;
}
