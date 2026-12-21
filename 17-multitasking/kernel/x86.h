/*
 * x86.h —— 包裝少數需要直接用組合語言的 CPU 指令
 * ---------------------------------------------------------------------------
 * C 語言沒有對應的語法可以做 I/O port 存取或停機，所以用 GCC 的
 * inline assembly（__asm__）包成小函式。
 */
#ifndef X86_H
#define X86_H

#include <stdint.h>

/* 寫一個 byte 到 I/O port（x86 的周邊裝置有獨立的 I/O 位址空間，0 ~ 0xFFFF） */
static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

/* 從 I/O port 讀一個 byte */
static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* 從 I/O port 讀一個 16 位元的 word（ATA 硬碟的資料 port 是 16 位元寬） */
static inline uint16_t inw(uint16_t port)
{
    uint16_t value;
    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* 寫一個 16 位元的 word 到 I/O port */
static inline void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

/* 等待一小段時間讓舊式裝置（如 PIC）來得及反應：寫入未使用的 port 0x80 */
static inline void io_wait(void)
{
    outb(0x80, 0);
}

/* 讓 CPU 休眠直到下一個中斷 */
static inline void hlt(void)
{
    __asm__ volatile("hlt");
}

/* 開啟中斷 */
static inline void sti(void)
{
    __asm__ volatile("sti");
}

/* 關閉中斷 */
static inline void cli(void)
{
    __asm__ volatile("cli");
}

/* 讀取 CR2：發生分頁錯誤（Page Fault）時，CPU 會把出錯的位址放在 CR2 */
static inline uint64_t read_cr2(void)
{
    uint64_t value;
    __asm__ volatile("mov %%cr2, %0" : "=r"(value));
    return value;
}

/* 讀取 CR3：目前使用的最上層分頁表（PML4）的實體位址 */
static inline uint64_t read_cr3(void)
{
    uint64_t value;
    __asm__ volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

/* 寫入 CR3：切換到另一套分頁表（另一個位址空間），同時清空 TLB */
static inline void write_cr3(uint64_t value)
{
    __asm__ volatile("mov %0, %%cr3" : : "r"(value) : "memory");
}

/* 讓 CPU 的 TLB（分頁快取）忘掉某個虛擬位址的舊對應 */
static inline void invlpg(uint64_t addr)
{
    __asm__ volatile("invlpg (%0)" : : "r"(addr) : "memory");
}

#endif
