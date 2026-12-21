#ifndef KEYBOARD_H
#define KEYBOARD_H

void keyboard_init(void);
int keyboard_has_char(void);    /* 緩衝區有按鍵嗎 */
int keyboard_read_char(void);   /* 取出一個按鍵，沒有回傳 -1（不等待） */

#endif
