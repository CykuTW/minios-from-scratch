/*
 * idt.c —— 中斷描述表（Interrupt Descriptor Table）
 * ---------------------------------------------------------------------------
 * IDT 告訴 CPU：「第 N 號中斷發生時要跳到哪裡」。x86 共有 256 個中斷向量：
 *     0 ~ 31   CPU 例外（除以零、分頁錯誤……），由 Intel 定義
 *     32 ~ 47  硬體中斷 IRQ 0 ~ 15（由 PIC 重新對應過來，見 pic.c）
 *     128（0x80） 系統呼叫（見 syscall.c）
 *     其他     未使用
 *
 * 64 位元模式的 IDT 表項（gate descriptor）為 16 bytes：
 *     offset[0:15] | selector | ist | type_attr | offset[16:31] | offset[32:63] | 保留
 * type_attr：
 *     bit 7     P   存在
 *     bit 5~6   DPL 哪個特權等級可以用 int 指令觸發它
 *     bit 0~3   Type：0xE = 64 位元中斷閘（進入時自動關中斷）
 *     0x8E = 存在、DPL 0、中斷閘
 *     0xEE = 存在、DPL 3、中斷閘（使用者程式可以用 int 0x80 觸發）
 */
#include "idt.h"
#include "gdt.h"
#include "kprintf.h"
#include "pic.h"
#include "syscall.h"
#include "process.h"
#include "vga.h"
#include "x86.h"

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;      /* 處理常式所在的程式碼段 */
    uint8_t  ist;           /* 中斷堆疊表索引，不使用時為 0 */
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

/* lidt 指令的運算元：IDT 大小 - 1 與 IDT 位址 */
struct idt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static struct idt_entry idt[256];

extern void *isr_stub_table[];      /* isr.asm 中 48 個入口的位址 */
extern void isr128(void);           /* 系統呼叫入口 */

/* 每條 IRQ 線的處理函式，由各驅動程式用 irq_register() 註冊 */
static irq_handler_t irq_handlers[16];

static const char *exception_names[32] = {
    "Divide Error", "Debug", "NMI", "Breakpoint",
    "Overflow", "Bound Range Exceeded", "Invalid Opcode", "Device Not Available",
    "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS", "Segment Not Present",
    "Stack-Segment Fault", "General Protection Fault", "Page Fault", "Reserved",
    "x87 FPU Error", "Alignment Check", "Machine Check", "SIMD Floating-Point",
    "Virtualization", "Control Protection", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
};

static void idt_set_gate(int vector, void *handler, uint8_t type_attr)
{
    uint64_t addr = (uint64_t)handler;
    idt[vector].offset_low  = addr & 0xFFFF;
    idt[vector].selector    = KERNEL_CS;
    idt[vector].ist         = 0;
    idt[vector].type_attr   = type_attr;
    idt[vector].offset_mid  = (addr >> 16) & 0xFFFF;
    idt[vector].offset_high = (addr >> 32) & 0xFFFFFFFF;
    idt[vector].reserved    = 0;
}

void idt_init(void)
{
    for (int i = 0; i < 48; i++)
        idt_set_gate(i, isr_stub_table[i], 0x8E);
    idt_set_gate(SYSCALL_VECTOR, isr128, 0xEE);   /* DPL = 3 */

    struct idt_pointer idtr = {
        .limit = sizeof(idt) - 1,
        .base  = (uint64_t)idt,
    };
    __asm__ volatile("lidt %0" : : "m"(idtr));
}

void irq_register(int irq, irq_handler_t handler)
{
    irq_handlers[irq] = handler;
}

/* 印出例外發生當下的暫存器，方便除錯 */
static void dump_frame(struct interrupt_frame *f)
{
    kprintf("  RIP=%lx  CS=%lx  RFLAGS=%lx  ERR=%lx\n", f->rip, f->cs, f->rflags, f->error_code);
    kprintf("  RAX=%lx  RBX=%lx  RCX=%lx  RDX=%lx\n", f->rax, f->rbx, f->rcx, f->rdx);
    kprintf("  RSI=%lx  RDI=%lx  RBP=%lx  RSP=%lx\n", f->rsi, f->rdi, f->rbp, f->rsp);
    if (f->vector == 14)    /* 分頁錯誤：CR2 = 出錯的位址 */
        kprintf("  CR2=%lx (faulting address)\n", read_cr2());
}

/*
 * 所有中斷的 C 語言總入口（由 isr.asm 的 isr_common 呼叫）
 */
void interrupt_handler(struct interrupt_frame *frame)
{
    /* 硬體中斷：交給註冊的驅動程式處理，然後通知 PIC 處理完畢 */
    if (frame->vector >= PIC_IRQ_BASE && frame->vector < PIC_IRQ_BASE + 16) {
        int irq = frame->vector - PIC_IRQ_BASE;
        if (irq_handlers[irq])
            irq_handlers[irq](frame);
        pic_send_eoi(irq);      /* 要在排程之前送：排程器可能閒置等待下一個中斷 */

        /*
         * 搶佔式多工：計時器中斷打斷的是使用者行程時，換下一個行程執行。
         * 若打斷的是核心本身（例如排程器閒置時），則什麼都不做，直接返回。
         */
        if (irq == 0 && (frame->cs & 3) == 3)
            schedule(frame);
        return;
    }

    if (frame->vector == SYSCALL_VECTOR) {
        syscall_handler(frame);
        return;
    }

    /*
     * 例外發生在使用者模式（CS 的低 2 位元 = 3）：
     * 錯的是使用者程式，不是核心，所以只結束該程式，核心繼續活著。
     */
    if ((frame->cs & 3) == 3) {
        vga_set_color(VGA_LIGHT_RED, VGA_BLACK);
        kprintf("\n[kernel] User program caused exception %ld (%s) at RIP=%lx\n",
                frame->vector, exception_names[frame->vector], frame->rip);
        if (frame->vector == 14)
            kprintf("[kernel] Page fault address: %lx, error code: %lx\n", read_cr2(), frame->error_code);
        vga_set_color(VGA_LIGHT_GRAY, VGA_BLACK);
        process_exit(frame, -1);    /* 行程被終止，結束碼 -1 */
        return;
    }

    if (frame->vector == 3) {
        /* 中斷點是「陷阱（trap）」：返回後會從 int3 的下一個指令繼續執行 */
        kprintf("[idt] Breakpoint (int3) at RIP=%lx, continuing...\n", frame->rip);
        return;
    }

    /* 其他例外視為致命錯誤：印出資訊後停機 */
    vga_set_color(VGA_WHITE, VGA_RED);
    kprintf("\n!!! CPU EXCEPTION %ld: %s !!!\n", frame->vector, exception_names[frame->vector]);
    dump_frame(frame);
    kprintf("System halted.\n");
    for (;;) {
        cli();
        hlt();
    }
}
