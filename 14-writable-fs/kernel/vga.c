/*
 * vga.c —— VGA 文字模式顯示驅動程式
 * ---------------------------------------------------------------------------
 * BIOS 開機後預設是 80x25 的彩色文字模式，顯示記憶體映射在實體位址 0xB8000。
 * 螢幕上每個字元格對應 2 bytes：
 *     低位元組 = ASCII 字元
 *     高位元組 = 顏色屬性（高 4 位 = 背景色，低 4 位 = 前景色）
 * 只要寫入這塊記憶體，畫面就會立即改變，不需要呼叫任何 BIOS。
 *
 * 游標（那個閃爍的底線）則由 VGA 控制器的暫存器決定，要透過 I/O port 設定。
 */
#include "vga.h"
#include "x86.h"

#define VGA_WIDTH  80
#define VGA_HEIGHT 25

static volatile uint16_t *const vga_buffer = (uint16_t *)0xB8000;
static int cursor_row;
static int cursor_col;
static uint8_t current_color = VGA_LIGHT_GRAY | (VGA_BLACK << 4);

/* 組合「字元 + 顏色」成一個 16 位元的字元格 */
static inline uint16_t vga_entry(char c, uint8_t color)
{
    return (uint16_t)(uint8_t)c | ((uint16_t)color << 8);
}

/*
 * 移動硬體游標。VGA CRT 控制器：先寫「暫存器編號」到 port 0x3D4，
 * 再從 port 0x3D5 寫入資料。0x0E / 0x0F 分別是游標位置的高 / 低位元組。
 */
static void update_cursor(void)
{
    uint16_t pos = (uint16_t)(cursor_row * VGA_WIDTH + cursor_col);
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)(pos >> 8));
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
}

/* 捲動：所有列往上移一列，最後一列清空 */
static void scroll(void)
{
    for (int i = 0; i < (VGA_HEIGHT - 1) * VGA_WIDTH; i++)
        vga_buffer[i] = vga_buffer[i + VGA_WIDTH];
    for (int i = (VGA_HEIGHT - 1) * VGA_WIDTH; i < VGA_HEIGHT * VGA_WIDTH; i++)
        vga_buffer[i] = vga_entry(' ', current_color);
    cursor_row = VGA_HEIGHT - 1;
}

void vga_clear(void)
{
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++)
        vga_buffer[i] = vga_entry(' ', current_color);
    cursor_row = 0;
    cursor_col = 0;
    update_cursor();
}

void vga_set_color(enum vga_color fg, enum vga_color bg)
{
    current_color = (uint8_t)(fg | (bg << 4));
}

/* 輸出一個字元，處理換行、退格與自動捲動 */
void vga_putc(char c)
{
    if (c == '\n') {                    /* 換行：到下一列開頭 */
        cursor_col = 0;
        cursor_row++;
    } else if (c == '\b') {             /* 退格：游標左移並清掉該格 */
        if (cursor_col > 0) {
            cursor_col--;
            vga_buffer[cursor_row * VGA_WIDTH + cursor_col] = vga_entry(' ', current_color);
        }
    } else {                            /* 一般字元 */
        vga_buffer[cursor_row * VGA_WIDTH + cursor_col] = vga_entry(c, current_color);
        cursor_col++;
        if (cursor_col >= VGA_WIDTH) {  /* 超過行尾就自動換行 */
            cursor_col = 0;
            cursor_row++;
        }
    }

    if (cursor_row >= VGA_HEIGHT)       /* 超過最後一列就捲動 */
        scroll();
    update_cursor();
}

void vga_puts(const char *s)
{
    while (*s)
        vga_putc(*s++);
}
