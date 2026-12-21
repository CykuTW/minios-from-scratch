/*
 * gdt.c —— 核心自己的 GDT 與 TSS
 * ---------------------------------------------------------------------------
 * loader 的 GDT 只有 ring 0 的段。要執行使用者程式（ring 3），需要：
 *   1. DPL = 3 的程式碼段與資料段：CPU 用 CS 的低 2 位元判斷目前特權等級（CPL）
 *   2. TSS（Task State Segment）：在 64 位元模式下它的主要用途只剩一個——
 *      記錄「從 ring 3 進入 ring 0 時要換用哪個堆疊」（rsp0）。
 *      使用者程式的堆疊不可信任，所以中斷/系統呼叫發生時 CPU 會自動切到 rsp0。
 *
 * 新的 GDT：
 *   0x00 空描述子
 *   0x08 核心程式碼段（64 位元，DPL 0）
 *   0x10 核心資料段（DPL 0）
 *   0x18 使用者資料段（DPL 3）
 *   0x20 使用者程式碼段（64 位元，DPL 3）
 *   0x28 TSS 描述子（64 位元模式下佔 16 bytes，即兩個表項）
 */
#include <stdint.h>
#include "gdt.h"
#include "string.h"

struct tss {
    uint32_t reserved0;
    uint64_t rsp0;          /* ring 3 → ring 0 時使用的堆疊 */
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];        /* 中斷堆疊表（本專案未使用） */
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;    /* I/O 權限位元圖的位置；設成 TSS 大小代表沒有 */
} __attribute__((packed));

struct gdt_pointer {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

static uint64_t gdt[7];
static struct tss tss;

/* 從使用者模式進入核心時使用的堆疊 */
static uint8_t kernel_stack[16384] __attribute__((aligned(16)));

/*
 * 建立一般段描述子。64 位元模式下 base/limit 會被忽略，
 * 重要的只有 access byte 與 flags：
 *   access: P(1) DPL(2) S(1) Type(4)
 *     0x9A 核心程式碼  0x92 核心資料  0xFA 使用者程式碼  0xF2 使用者資料
 *   flags : 0x2 = L 位元（64 位元程式碼段）
 */
static uint64_t make_segment(uint8_t access, uint8_t flags)
{
    return ((uint64_t)access << 40) | ((uint64_t)flags << 52);
}

void gdt_init(void)
{
    gdt[0] = 0;
    gdt[1] = make_segment(0x9A, 0x2);   /* 0x08 核心程式碼 */
    gdt[2] = make_segment(0x92, 0x0);   /* 0x10 核心資料 */
    gdt[3] = make_segment(0xF2, 0x0);   /* 0x18 使用者資料 */
    gdt[4] = make_segment(0xFA, 0x2);   /* 0x20 使用者程式碼 */

    /* TSS */
    memset(&tss, 0, sizeof(tss));
    tss.rsp0 = (uint64_t)(kernel_stack + sizeof(kernel_stack));
    tss.iomap_base = sizeof(tss);

    /*
     * TSS 描述子（16 bytes）：
     *   低 8 bytes：limit[0:15] base[0:23] access(0x89 = 存在、64 位元可用 TSS) base[24:31]
     *   高 8 bytes：base[32:63]
     */
    uint64_t base = (uint64_t)&tss;
    uint64_t limit = sizeof(tss) - 1;
    gdt[5] = (limit & 0xFFFF)
           | ((base & 0xFFFFFF) << 16)
           | ((uint64_t)0x89 << 40)
           | (((base >> 24) & 0xFF) << 56);
    gdt[6] = base >> 32;

    struct gdt_pointer gdtr = { .limit = sizeof(gdt) - 1, .base = (uint64_t)gdt };

    /*
     * 載入新 GDT 後要重新載入所有段暫存器：
     *   - CS 不能直接 mov，用「推入新 CS 與返回位址，再 lretq（遠返回）」的技巧
     *   - 其他段暫存器直接 mov
     * 最後用 ltr 載入 TSS 選擇子。
     */
    __asm__ volatile(
        "lgdt %0\n\t"
        "pushq %1\n\t"              /* 新 CS */
        "leaq 1f(%%rip), %%rax\n\t"
        "pushq %%rax\n\t"           /* 返回位址 = 下面的標籤 1 */
        "lretq\n\t"
        "1:\n\t"
        "movw %2, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %%ax, %%ss\n\t"
        "movw %3, %%ax\n\t"
        "ltr %%ax\n\t"
        :
        : "m"(gdtr), "i"(KERNEL_CS), "i"(KERNEL_DS), "i"(TSS_SEL)
        : "rax", "memory");
}
