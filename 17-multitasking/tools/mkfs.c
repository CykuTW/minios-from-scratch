/*
 * mkfs.c —— 在「主機（Linux）」上執行的工具：把一組檔案打包成 miniFS 映像檔
 * ---------------------------------------------------------------------------
 * 用法：mkfs <輸出映像檔> <檔案1> [檔案2] ...
 *
 * 這是一般的 Linux 程式（可以用 stdio），不在 miniOS 裡面執行。
 * Makefile 會用它把 files/ 資料夾打包成 build/fs.img，再接到磁碟映像檔的 LBA 128。
 * 磁碟格式定義在 kernel/fs_format.h，核心讀取時用的是同一份定義。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/fs_format.h"

#define SECTOR_SIZE 512
#define FS_TOTAL_SECTORS 2048       /* 檔案系統總大小：2048 個磁區 = 1 MB，剩下的空間留給新檔案 */

/* 取出路徑的最後一段當作檔名，例如 "files/hello.txt" → "hello.txt" */
static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <output.img> <files...>\n", argv[0]);
        return 1;
    }
    int file_count = argc - 2;
    if (file_count > FS_MAX_FILES) {
        fprintf(stderr, "mkfs: too many files (max %d)\n", FS_MAX_FILES);
        return 1;
    }

    FILE *out = fopen(argv[1], "wb");
    if (!out) {
        perror(argv[1]);
        return 1;
    }

    struct fs_directory dir;
    memset(&dir, 0, sizeof(dir));
    dir.header.magic = FS_MAGIC;
    dir.header.file_count = (uint32_t)file_count;

    /* 先寫一個空的目錄磁區佔位，等所有檔案寫完、知道位置後再回頭填寫 */
    fwrite(&dir, sizeof(dir), 1, out);
    uint32_t next_sector = 1;

    for (int i = 0; i < file_count; i++) {
        const char *path = argv[i + 2];
        const char *name = base_name(path);
        if (strlen(name) >= FS_NAME_MAX) {
            fprintf(stderr, "mkfs: file name too long: %s\n", name);
            return 1;
        }

        FILE *in = fopen(path, "rb");
        if (!in) {
            perror(path);
            return 1;
        }

        /* 一次讀一個磁區並寫出，最後一個磁區不足的部分補 0 */
        uint32_t size = 0;
        unsigned char sector[SECTOR_SIZE];
        size_t n;
        while ((n = fread(sector, 1, SECTOR_SIZE, in)) > 0) {
            memset(sector + n, 0, SECTOR_SIZE - n);
            fwrite(sector, SECTOR_SIZE, 1, out);
            size += (uint32_t)n;
        }
        fclose(in);

        strcpy(dir.entries[i].name, name);
        dir.entries[i].start_sector = next_sector;
        dir.entries[i].size = size;
        next_sector += (size + SECTOR_SIZE - 1) / SECTOR_SIZE;

        printf("mkfs: %-23s %6u bytes at sector %u\n", name, size, dir.entries[i].start_sector);
    }

    if (next_sector > FS_TOTAL_SECTORS) {
        fprintf(stderr, "mkfs: files too large (max %d sectors)\n", FS_TOTAL_SECTORS);
        return 1;
    }
    dir.header.total_sectors = FS_TOTAL_SECTORS;
    dir.header.next_free_sector = next_sector;

    /* 補 0 到檔案系統的總大小，讓之後新增的檔案有地方放 */
    unsigned char zero[SECTOR_SIZE] = {0};
    for (uint32_t s = next_sector; s < FS_TOTAL_SECTORS; s++)
        fwrite(zero, SECTOR_SIZE, 1, out);
    printf("mkfs: %u of %d sectors used\n", next_sector, FS_TOTAL_SECTORS);

    /* 回到開頭，寫入真正的目錄磁區 */
    fseek(out, 0, SEEK_SET);
    fwrite(&dir, sizeof(dir), 1, out);
    fclose(out);
    return 0;
}
