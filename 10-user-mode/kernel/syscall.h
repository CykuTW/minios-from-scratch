#ifndef SYSCALL_H
#define SYSCALL_H

#include "idt.h"

#define SYSCALL_VECTOR 0x80

/* 系統呼叫編號（使用者程式放在 RAX） */
#define SYS_EXIT   0    /* exit(code)            結束程式 */
#define SYS_WRITE  1    /* write(buf, len)       輸出到螢幕 */

void syscall_handler(struct interrupt_frame *frame);

#endif
