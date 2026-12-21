#ifndef KPRINTF_H
#define KPRINTF_H

/*
 * 核心用的格式化輸出（簡化版 printf），輸出到 VGA 螢幕。
 * 支援：%c %s %d %u %x %p %%，'l' 修飾（%ld %lu %lx），以及寬度與補 0（如 %08x）
 */
void kprintf(const char *fmt, ...);

#endif
