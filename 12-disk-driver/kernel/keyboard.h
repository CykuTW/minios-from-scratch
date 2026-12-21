#ifndef KEYBOARD_H
#define KEYBOARD_H

void keyboard_init(void);
char keyboard_getchar(void);    /* 阻塞式：等到有按鍵才返回 */

#endif
