/*
 * idt.h —— 中斷描述表（IDT）與中斷處理
 */
#ifndef IDT_H
#define IDT_H

#include <stdint.h>

/*
 * 中斷發生時堆疊上的內容（由低位址到高位址），
 * 前半段由 isr.asm 推入，後半段由 CPU 自動推入。
 */
struct interrupt_frame {
    /* isr_common 推入的一般暫存器 */
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    /* 各中斷入口推入的 */
    uint64_t vector;        /* 中斷向量號碼 */
    uint64_t error_code;    /* 錯誤碼（沒有的話是 0） */
    /* CPU 自動推入的 */
    uint64_t rip, cs, rflags, rsp, ss;
};

/* 硬體中斷（IRQ）處理函式的型別 */
typedef void (*irq_handler_t)(struct interrupt_frame *frame);

void idt_init(void);
void irq_register(int irq, irq_handler_t handler);

#endif
