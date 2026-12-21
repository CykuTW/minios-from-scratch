#ifndef ATA_H
#define ATA_H

#include <stdint.h>

#define SECTOR_SIZE 512

/* 讀取一個磁區（512 bytes）到 buf。成功回傳 0，失敗回傳 -1 */
int ata_read_sector(uint32_t lba, void *buf);

/* 把 buf 的 512 bytes 寫入一個磁區。成功回傳 0，失敗回傳 -1 */
int ata_write_sector(uint32_t lba, const void *buf);

#endif
