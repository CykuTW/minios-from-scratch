#ifndef FS_H
#define FS_H

#include <stdint.h>
#include "fs_format.h"

#define FS_START_LBA 128    /* miniFS 在磁碟上的起點（與 Makefile 的 FS_LBA 一致） */

int fs_init(void);
const struct fs_entry *fs_get(uint32_t index);      /* 第 index 個檔案，沒有則回傳 0 */
const struct fs_entry *fs_find(const char *name);   /* 依檔名尋找，找不到回傳 0 */
int64_t fs_read(const struct fs_entry *file, uint32_t offset, void *buf, uint32_t len);
int64_t fs_write(const char *name, const void *buf, uint32_t len);  /* 建立或覆寫整個檔案 */
int fs_delete(const char *name);

#endif
