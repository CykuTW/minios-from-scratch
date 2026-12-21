/*
 * fs.c —— miniFS 檔案系統（可讀寫）
 * ---------------------------------------------------------------------------
 * 檔案系統要解決的問題：磁碟只認得「第幾個磁區」，人卻想用「檔名」存取資料。
 * 檔案系統就是在磁碟上記錄「檔名 → 資料在哪些磁區、有多大」的對照表（目錄），
 * 並提供依檔名讀取的功能。
 *
 * 磁碟格式見 fs_format.h。運作方式：
 *   fs_init()：用 ATA 驅動讀出目錄磁區，檢查魔術數字，並保留在記憶體中
 *   fs_find()：在目錄中依檔名找到表項
 *   fs_read()：把「檔案內的位移」換算成「磁碟上的磁區」，一個磁區一個磁區地讀
 *   fs_write()：配置空間、寫入資料磁區，最後把目錄磁區寫回磁碟（第 14 章）
 *   fs_delete()：從目錄移除表項並寫回（第 14 章）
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
    kprintf("[fs] miniFS mounted at LBA %d: %u files, %u/%u sectors used\n", FS_START_LBA,
            directory.header.file_count, directory.header.next_free_sector, directory.header.total_sectors);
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

/* 把記憶體中的目錄寫回磁碟。目錄有任何變動都要呼叫，否則重開機就不見了 */
static int save_directory(void)
{
    return ata_write_sector(FS_START_LBA, &directory);
}

static int find_index(const char *name)
{
    for (uint32_t i = 0; i < directory.header.file_count; i++) {
        if (strcmp(directory.entries[i].name, name) == 0)
            return (int)i;
    }
    return -1;
}

/*
 * 建立或覆寫檔案，內容為 buf 的 len bytes。回傳寫入的 bytes 數，失敗回傳 -1。
 *
 * 寫入順序很重要：先寫「資料」，最後才寫「目錄」。
 * 如果寫到一半斷電，目錄仍然指向舊資料（或檔案還不存在），檔案系統不會壞掉；
 * 反過來的話，目錄可能會指向還沒寫好的垃圾資料。
 */
int64_t fs_write(const char *name, const void *buf, uint32_t len)
{
    size_t name_len = strlen(name);
    if (!mounted || name_len == 0 || name_len >= FS_NAME_MAX)
        return -1;

    struct fs_header *hdr = &directory.header;
    uint32_t sectors = (len + SECTOR_SIZE - 1) / SECTOR_SIZE;

    /* 1. 找到目錄項；不存在就準備一個新的（目錄滿了就失敗） */
    int index = find_index(name);
    int is_new = index < 0;
    if (is_new) {
        if (hdr->file_count >= FS_MAX_FILES)
            return -1;
        index = (int)hdr->file_count;
    }
    struct fs_entry *file = &directory.entries[index];

    /* 2. 決定資料放在哪裡：原位置放得下就覆寫，否則從尾端配置新空間 */
    uint32_t start = file->start_sector;
    uint32_t old_sectors = (file->size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    if (is_new || sectors > old_sectors) {
        if (sectors > hdr->total_sectors - hdr->next_free_sector)
            return -1;                          /* 磁碟空間不足 */
        start = hdr->next_free_sector;
    }

    /* 3. 一個磁區一個磁區寫入資料，最後一個磁區不足的部分補 0 */
    const uint8_t *src = buf;
    for (uint32_t i = 0; i < sectors; i++) {
        uint32_t chunk = len - i * SECTOR_SIZE;
        if (chunk > SECTOR_SIZE)
            chunk = SECTOR_SIZE;
        memset(sector_buf, 0, SECTOR_SIZE);
        memcpy(sector_buf, src + i * SECTOR_SIZE, chunk);
        if (ata_write_sector(FS_START_LBA + start + i, sector_buf) < 0)
            return -1;
    }

    /* 4. 資料寫完了，才更新目錄並寫回磁碟 */
    if (is_new) {
        memset(file, 0, sizeof(*file));
        memcpy(file->name, name, name_len + 1);
        hdr->file_count++;
    }
    if (start == hdr->next_free_sector)
        hdr->next_free_sector += sectors;
    file->start_sector = start;
    file->size = len;
    if (save_directory() < 0)
        return -1;
    return len;
}

/* 刪除檔案：把最後一個目錄項搬到被刪除的位置，檔案數減一（資料空間不回收） */
int fs_delete(const char *name)
{
    int index = mounted ? find_index(name) : -1;
    if (index < 0)
        return -1;

    struct fs_header *hdr = &directory.header;
    directory.entries[index] = directory.entries[hdr->file_count - 1];
    memset(&directory.entries[hdr->file_count - 1], 0, sizeof(struct fs_entry));
    hdr->file_count--;
    return save_directory();
}
