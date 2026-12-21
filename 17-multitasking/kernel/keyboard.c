/*
 * keyboard.c —— PS/2 鍵盤驅動程式
 * ---------------------------------------------------------------------------
 * 每次按下或放開按鍵，鍵盤控制器就觸發 IRQ 1，並把一個「掃描碼（scancode）」
 * 放在 I/O port 0x60 等我們讀取。
 *
 * 掃描碼（Scancode Set 1，PC 預設）：
 *   - 按下（make code）：例如 'A' 鍵 = 0x1E
 *   - 放開（break code）：make code | 0x80，例如放開 'A' = 0x9E
 *   - 掃描碼代表「哪一顆鍵」，不是字元。要配合 Shift 狀態自己查表轉成 ASCII。
 *
 * 資料流：
 *   鍵盤 → IRQ 1 → keyboard_handler() 轉成字元放進環形緩衝區
 *   → 程式呼叫 keyboard_read_char() 從緩衝區取出
 */
#include <stdint.h>
#include "keyboard.h"
#include "idt.h"
#include "pic.h"
#include "x86.h"

#define KBD_DATA_PORT 0x60

#define SC_LSHIFT        0x2A
#define SC_RSHIFT        0x36
#define SC_RELEASE_BIT   0x80

/* 美式鍵盤：掃描碼 → ASCII（沒按 Shift）。0 代表不產生字元的鍵 */
static const char scancode_normal[128] = {
    0,   27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',  /* 0x00-0x0E */
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',    /* 0x0F-0x1C */
    0,   'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',          /* 0x1D-0x29 */
    0,   '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,            /* 0x2A-0x36 */
    '*', 0,   ' ',                                                            /* 0x37-0x39 */
};

/* 按住 Shift 時 */
static const char scancode_shift[128] = {
    0,   27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0,   'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0,   '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,
    '*', 0,   ' ',
};

/*
 * 環形緩衝區（ring buffer）：中斷處理常式寫入（head），一般程式讀出（tail）。
 * head == tail 代表空的。
 */
#define KBD_BUFFER_SIZE 128
static volatile char buffer[KBD_BUFFER_SIZE];
static volatile int head;
static volatile int tail;

static int shift_pressed;

static void keyboard_handler(struct interrupt_frame *frame)
{
    (void)frame;
    uint8_t scancode = inb(KBD_DATA_PORT);  /* 一定要讀，否則鍵盤不會再送下一個 */

    /* 追蹤 Shift 的按下與放開 */
    if (scancode == SC_LSHIFT || scancode == SC_RSHIFT) {
        shift_pressed = 1;
        return;
    }
    if (scancode == (SC_LSHIFT | SC_RELEASE_BIT) || scancode == (SC_RSHIFT | SC_RELEASE_BIT)) {
        shift_pressed = 0;
        return;
    }

    /* 忽略「放開」事件，以及方向鍵等擴充鍵（以 0xE0 開頭，這裡不處理） */
    if (scancode & SC_RELEASE_BIT)
        return;

    char c = shift_pressed ? scancode_shift[scancode] : scancode_normal[scancode];
    if (c == 0)
        return;

    /* 放進緩衝區；滿了就丟掉這個字元 */
    int next = (head + 1) % KBD_BUFFER_SIZE;
    if (next != tail) {
        buffer[head] = c;
        head = next;
    }
}

void keyboard_init(void)
{
    irq_register(1, keyboard_handler);
    pic_unmask(1);
}

/* 緩衝區裡有沒有按鍵 */
int keyboard_has_char(void)
{
    return head != tail;
}

/*
 * 取出一個按鍵，沒有就回傳 -1（不等待）。
 * 第 17 章起，「等待按鍵」由排程器負責：沒有按鍵的行程會被 BLOCKED，
 * CPU 去執行別的行程，而不是在這裡空等。
 */
int keyboard_read_char(void)
{
    if (head == tail)
        return -1;
    char c = buffer[tail];
    tail = (tail + 1) % KBD_BUFFER_SIZE;
    return (unsigned char)c;
}
