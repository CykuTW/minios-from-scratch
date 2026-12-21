/*
 * fs_format.h —— miniFS 的磁碟格式
 * ---------------------------------------------------------------------------
 * 這個標頭檔同時被「核心（kernel/fs.c）」和「主機上的建檔工具（tools/mkfs.c）」使用，
 * 確保寫入與讀取兩邊對磁碟格式的理解完全一致。
 *
 * miniFS 是為了教學設計的極簡檔案系統（第 14 章起可寫入）：
 *   - 只有一層目錄（根目錄），沒有子目錄
 *   - 目錄只佔一個磁區，最多 15 個檔案
 *   - 每個檔案的資料存放在「連續」的磁區中
 *
 * 磁碟配置（以 miniFS 的起點為第 0 個磁區）：
 *
 *   磁區 0          目錄磁區：fs_header（32 bytes）+ fs_entry × 15（每個 32 bytes）
 *   磁區 1 ~        檔案資料，每個檔案從新的磁區開始，最後一個磁區不足的部分補 0
 *   ...             next_free_sector 之後到 total_sectors 為止：尚未使用的空間
 *
 * 寫入時的空間配置（第 14 章）：
 *   - 新檔案、或內容變大放不下原位置 → 從 next_free_sector 切一段新空間（只往後長）
 *   - 內容沒有變大 → 直接覆寫原位置
 *   - 刪除檔案只移除目錄項，空間不會回收
 *   這讓程式非常簡單，代價是空間會漸漸被浪費（真實檔案系統用空閒位元圖解決）。
 *
 *   ┌──────────┬────────────┬──────────┬───────────────┐
 *   │ 目錄磁區  │ hello.txt  │ readme.txt (2 個磁區)      │ ...
 *   └──────────┴────────────┴──────────┴───────────────┘
 *     磁區 0       磁區 1       磁區 2 ~ 3
 */
#ifndef FS_FORMAT_H
#define FS_FORMAT_H

#include <stdint.h>

#define FS_MAGIC     0x3153464D     /* 'M' 'F' 'S' '1'（little-endian 存放） */
#define FS_NAME_MAX  24             /* 檔名最長 23 字元 + 結尾的 '\0' */
#define FS_MAX_FILES 15

struct fs_header {
    uint32_t magic;                 /* 必須是 FS_MAGIC，用來確認這真的是 miniFS */
    uint32_t file_count;            /* 檔案數量 */
    uint32_t total_sectors;         /* 整個檔案系統的大小（磁區數，含目錄磁區） */
    uint32_t next_free_sector;      /* 下一個可以配置給檔案的磁區 */
    uint8_t  reserved[16];
} __attribute__((packed));

struct fs_entry {
    char     name[FS_NAME_MAX];     /* 檔名（以 '\0' 結尾） */
    uint32_t start_sector;          /* 資料起始磁區（相對於 miniFS 起點） */
    uint32_t size;                  /* 檔案大小（bytes） */
} __attribute__((packed));

/* 目錄磁區 = 剛好 512 bytes */
struct fs_directory {
    struct fs_header header;
    struct fs_entry  entries[FS_MAX_FILES];
} __attribute__((packed));

#endif
