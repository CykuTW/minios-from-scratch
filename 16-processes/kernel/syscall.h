#ifndef SYSCALL_H
#define SYSCALL_H

#include "idt.h"

#define SYSCALL_VECTOR 0x80

/*
 * 系統呼叫編號（使用者程式放在 RAX）
 * 必須與 user/ulib.h 一致
 */
#define SYS_EXIT    0   /* exit(code)        結束程式 */
#define SYS_WRITE   1   /* write(buf, len)   輸出到螢幕 */
#define SYS_GETCHAR 2   /* getchar()         讀取一個按鍵（阻塞） */
#define SYS_CLEAR   3   /* clear()           清除螢幕 */
#define SYS_UPTIME  4   /* uptime()          開機至今的 tick 數 */
#define SYS_MEMINFO 5   /* meminfo()         剩餘的實體頁框數 */
#define SYS_REBOOT  6   /* reboot()          重新開機 */
#define SYS_DISK_READ 7 /* disk_read(lba, buf) 讀取一個磁區（512 bytes） */
#define SYS_FILE_LIST 8 /* file_list(index, info)            取得第 index 個檔案的資訊 */
#define SYS_FILE_READ 9 /* file_read(name, offset, buf, len) 讀取檔案內容 */
#define SYS_FILE_WRITE  10  /* file_write(name, buf, len)   建立或覆寫檔案 */
#define SYS_FILE_DELETE 11  /* file_delete(name)            刪除檔案 */
#define SYS_EXEC        12  /* exec(name, args)             執行程式，等它結束後回傳結束碼 */
#define SYS_GETPID      13  /* getpid()                     目前行程的編號 */

/* SYS_FILE_LIST 回傳給使用者的檔案資訊（必須與 user/ulib.h 一致） */
struct file_info {
    char     name[24];
    uint32_t size;
};

void syscall_handler(struct interrupt_frame *frame);

#endif
