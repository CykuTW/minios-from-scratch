/*
 * pic.c —— 8259 可程式中斷控制器（Programmable Interrupt Controller）
 * ---------------------------------------------------------------------------
 * 鍵盤、計時器等硬體裝置透過「IRQ 線」通知 CPU。傳統 PC 有兩顆 8259 PIC 串接：
 *     主 PIC（Master）：IRQ 0 ~ 7，  命令 port 0x20，資料 port 0x21
 *     從 PIC（Slave） ：IRQ 8 ~ 15，命令 port 0xA0，資料 port 0xA1
 *     （從 PIC 接在主 PIC 的 IRQ 2 上）
 *
 * 問題：BIOS 預設把 IRQ 0 ~ 7 對應到中斷向量 8 ~ 15，與 CPU 例外（8 = 雙重錯誤…）
 * 衝突。所以要「重新對應（remap）」到 32 ~ 47。
 *
 * 常見的 IRQ：
 *     IRQ 0 = 計時器（PIT）  IRQ 1 = 鍵盤  IRQ 14 = 主 IDE 硬碟
 */
#include "pic.h"
#include "x86.h"

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1
#define PIC_EOI   0x20      /* End Of Interrupt 命令 */

/*
 * 初始化：依序送出 4 個初始化命令字（ICW1 ~ ICW4）給兩顆 PIC
 */
void pic_init(void)
{
    /* ICW1：開始初始化，並告知之後會送 ICW4 */
    outb(PIC1_CMD, 0x11);  io_wait();
    outb(PIC2_CMD, 0x11);  io_wait();

    /* ICW2：中斷向量的起始號碼（這就是 remap 的關鍵） */
    outb(PIC1_DATA, PIC_IRQ_BASE);      io_wait();   /* IRQ 0~7  → 32~39 */
    outb(PIC2_DATA, PIC_IRQ_BASE + 8);  io_wait();   /* IRQ 8~15 → 40~47 */

    /* ICW3：主從串接方式 */
    outb(PIC1_DATA, 0x04);  io_wait();  /* 主 PIC：從 PIC 接在 IRQ 2（bit 2） */
    outb(PIC2_DATA, 0x02);  io_wait();  /* 從 PIC：我的編號是 2 */

    /* ICW4：8086 模式 */
    outb(PIC1_DATA, 0x01);  io_wait();
    outb(PIC2_DATA, 0x01);  io_wait();

    /*
     * 中斷遮罩（IMR）：bit = 1 代表遮蔽（不接收）該 IRQ。
     * 先全部遮蔽，只開啟 IRQ 2（串接從 PIC 用），之後由驅動程式各自 unmask。
     */
    outb(PIC1_DATA, 0xFB);  /* 1111 1011 */
    outb(PIC2_DATA, 0xFF);
}

/* 開啟某條 IRQ 線 */
void pic_unmask(int irq)
{
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    if (irq >= 8)
        irq -= 8;
    outb(port, inb(port) & ~(1 << irq));
}

/*
 * 通知 PIC「這個中斷處理完了」。沒有送 EOI 的話，PIC 不會再送同等級以下的中斷。
 * 來自從 PIC 的中斷，兩顆 PIC 都要送。
 */
void pic_send_eoi(int irq)
{
    if (irq >= 8)
        outb(PIC2_CMD, PIC_EOI);
    outb(PIC1_CMD, PIC_EOI);
}
