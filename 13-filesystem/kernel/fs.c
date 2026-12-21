/*
 * fs.c —— miniFS 檔案系統（唯讀）
 * ---------------------------------------------------------------------------
 * 檔案系統要解決的問題：磁碟只認得「第幾個磁區」，人卻想用「檔名」存取資料。
 * 檔案系統就是在磁碟上記錄「檔名 → 資料在哪些磁區、有多大」的對照表（目錄），
 * 並提供依檔名讀取的功能。
 *
 * 磁碟格式見 fs_format.h。運作方式：
 *   fs_init()：用 ATA 驅動讀出目錄磁區，檢查魔術數字，並保留在記憶體中
 *   fs_find()：在目錄中依檔名找到表項
 *   fs_read()：把「檔案內的位移」換算成「磁碟上的磁區」，一個磁區一個磁區地讀
 */
#include "fs.h"
#include "ata.h"
#include "string.h"
#include "kprintf.h"

static struct fs_directory directory;   /* 目錄磁區的快取，開機時讀一次 */
static int mounted;
static uint8_t sector_buf[SECTOR_SIZE];

int fs_init(void)
{
    if (ata_read_sector(FS_START_LBA, &directory) < 0) {
        kprintf("[fs] cannot read directory sector\n");
        return -1;
    }
    if (directory.header.magic != FS_MAGIC || directory.header.file_count > FS_MAX_FILES) {
        kprintf("[fs] no miniFS found at LBA %d\n", FS_START_LBA);
        return -1;
    }
    mounted = 1;
    kprintf("[fs] miniFS mounted at LBA %d: %u files\n", FS_START_LBA, directory.header.file_count);
    return 0;
}

const struct fs_entry *fs_get(uint32_t index)
{
    if (!mounted || index >= directory.header.file_count)
        return 0;
    return &directory.entries[index];
}

const struct fs_entry *fs_find(const char *name)
{
    for (uint32_t i = 0; mounted && i < directory.header.file_count; i++) {
        if (strcmp(directory.entries[i].name, name) == 0)
            return &directory.entries[i];
    }
    return 0;
}

/*
 * 從檔案的 offset 處讀取最多 len bytes 到 buf，回傳實際讀到的 bytes 數（0 = 已到檔尾）。
 *
 * 例：讀 offset = 700、len = 100
 *     700 / 512 = 第 1 個磁區（檔案內），700 % 512 = 磁區內位移 188
 *     → 讀出磁區 start_sector + 1，從第 188 個 byte 開始複製 100 bytes
 */
int64_t fs_read(const struct fs_entry *file, uint32_t offset, void *buf, uint32_t len)
{
    if (offset >= file->size)
        return 0;
    if (len > file->size - offset)          /* 不要讀超過檔尾 */
        len = file->size - offset;

    uint8_t *dst = buf;
    uint32_t done = 0;
    while (done < len) {
        uint32_t pos = offset + done;
        uint32_t lba = FS_START_LBA + file->start_sector + pos / SECTOR_SIZE;
        uint32_t in_sector = pos % SECTOR_SIZE;
        uint32_t chunk = SECTOR_SIZE - in_sector;   /* 這個磁區剩下的部分 */
        if (chunk > len - done)
            chunk = len - done;

        if (ata_read_sector(lba, sector_buf) < 0)
            return -1;
        memcpy(dst + done, sector_buf + in_sector, chunk);
        done += chunk;
    }
    return done;
}
