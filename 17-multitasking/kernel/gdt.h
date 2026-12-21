#ifndef GDT_H
#define GDT_H

/* 段選擇子（selector）= GDT 索引 * 8 | RPL（請求特權等級） */
#define KERNEL_CS 0x08          /* 核心程式碼段 */
#define KERNEL_DS 0x10          /* 核心資料段 */
#define USER_DS   (0x18 | 3)    /* 使用者資料段，RPL = 3 */
#define USER_CS   (0x20 | 3)    /* 使用者程式碼段，RPL = 3 */
#define TSS_SEL   0x28          /* TSS */

void gdt_init(void);

#endif
