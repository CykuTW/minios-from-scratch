/*
 * ulib.h —— 使用者程式的迷你 C 函式庫
 * ---------------------------------------------------------------------------
 * 真正的 C 函式庫（如 glibc）裡的 printf、getchar 最後也都是呼叫系統呼叫。
 * 這裡做一個最小版本：系統呼叫包裝 + 幾個字串函式 + 簡化版 printf。
 */
#ifndef ULIB_H
#define ULIB_H

#include <stddef.h>
#include <stdint.h>

/* 系統呼叫編號：必須與 kernel/syscall.h 一致 */
#define SYS_EXIT    0
#define SYS_WRITE   1
#define SYS_GETCHAR 2
#define SYS_CLEAR   3
#define SYS_UPTIME  4
#define SYS_MEMINFO 5
#define SYS_REBOOT  6
#define SYS_DISK_READ 7
#define SYS_FILE_LIST 8
#define SYS_FILE_READ 9
#define SYS_FILE_WRITE  10
#define SYS_FILE_DELETE 11
#define SYS_EXEC        12
#define SYS_GETPID      13

/* exec 失敗時的回傳值（必須與 kernel/process.h 一致） */
#define EXEC_ERR_NOT_FOUND (-100)
#define EXEC_ERR_NOT_EXEC  (-101)
#define EXEC_ERR_NO_PROC   (-102)

/* 檔案資訊（必須與 kernel/syscall.h 一致） */
struct file_info {
    char     name[24];
    uint32_t size;
};

/* 系統呼叫包裝 */
void     exit(int code);
int64_t  write(const char *buf, size_t len);
char     getchar(void);
void     clear(void);
uint64_t uptime_ticks(void);
uint64_t free_pages(void);
void     reboot(void);
int64_t  disk_read(uint32_t lba, void *buf);   /* buf 至少 512 bytes */
int      file_list(int index, struct file_info *info);   /* 成功 0，沒有第 index 個檔案 -1 */
int64_t  file_read(const char *name, uint32_t offset, void *buf, uint32_t len);
                                                /* 回傳讀到的 bytes 數，0 = 檔尾，-1 = 找不到 */
int64_t  file_write(const char *name, const void *buf, uint32_t len);  /* 建立或覆寫，失敗 -1 */
int      file_delete(const char *name);                                 /* 成功 0，失敗 -1 */
int64_t  exec(const char *name, const char *args);  /* 執行程式並等它結束：回傳結束碼或 EXEC_ERR_* */
int      getpid(void);                                /* 目前行程的編號 */

/* 字串 */
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
int    atoi(const char *s);     /* 十進位字串轉整數 */
void  *memset(void *dst, int value, size_t n);
void  *memcpy(void *dst, const void *src, size_t n);

/* 輸出 */
void putchar(char c);
void puts(const char *s);       /* 注意：不會自動加換行 */
void printf(const char *fmt, ...);   /* 支援 %c %s %d %u %x %%、'l'、寬度補 0（如 %02x） */

#endif
