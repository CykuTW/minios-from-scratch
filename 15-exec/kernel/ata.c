/*
 * ata.c —— ATA（IDE）硬碟驅動程式，PIO 模式
 * ---------------------------------------------------------------------------
 * 開機時我們靠 BIOS int 0x13 讀磁碟，但進入保護模式 / 長模式後就不能用 BIOS 了。
 * 核心要自己讀磁碟，就得直接和磁碟控制器溝通。
 *
 * ATA（又稱 IDE / PATA）是最古老、最簡單的硬碟介面，QEMU 預設就模擬它。
 * 「PIO（Programmed I/O）」模式代表資料由 CPU 一個字一個字地從 I/O port 搬：
 * 速度慢，但完全不需要設定 DMA 或中斷，最適合學習。
 *
 * 主要 ATA 通道（Primary bus）的 I/O port：
 *     0x1F0  資料（16 位元，一次讀一個 word）
 *     0x1F1  錯誤資訊
 *     0x1F2  要讀寫的磁區數
 *     0x1F3  LBA 位元 0  ~ 7
 *     0x1F4  LBA 位元 8  ~ 15
 *     0x1F5  LBA 位元 16 ~ 23
 *     0x1F6  磁碟選擇：bit 4 = 主/從碟，bit 6 = LBA 模式，低 4 位 = LBA 位元 24 ~ 27
 *     0x1F7  寫入時是「命令」，讀取時是「狀態」
 *     0x3F6  替代狀態（讀取它不會影響控制器狀態，適合拿來延遲）
 *
 * 讀一個磁區的流程（28 位元 LBA）：
 *     1. 等待磁碟不忙（BSY = 0）
 *     2. 寫入磁碟選擇、磁區數、LBA
 *     3. 送出命令 0x20（READ SECTORS）
 *     4. 等待 BSY = 0 且 DRQ = 1（資料準備好了）
 *     5. 從 0x1F0 讀 256 次 16 位元 = 512 bytes
 *
 * 寫入一個磁區（第 14 章）的流程幾乎一樣：
 *     命令改成 0x30（WRITE SECTORS），DRQ = 1 後改成「寫」256 次到 0x1F0，
 *     最後送 0xE7（CACHE FLUSH），確保資料真的從磁碟快取寫進碟片。
 *
 * 這裡用「輪詢（polling）」等待磁碟，不使用 IRQ 14（PIC 上它一直是被遮蔽的）。
 */
#include "ata.h"
#include "x86.h"

#define ATA_DATA        0x1F0
#define ATA_SECTOR_CNT  0x1F2
#define ATA_LBA_LOW     0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HIGH    0x1F5
#define ATA_DRIVE       0x1F6
#define ATA_STATUS      0x1F7   /* 讀 */
#define ATA_COMMAND     0x1F7   /* 寫 */
#define ATA_ALT_STATUS  0x3F6

/* 狀態暫存器的位元 */
#define ATA_SR_BSY  0x80        /* 忙碌中 */
#define ATA_SR_DF   0x20        /* 磁碟故障 */
#define ATA_SR_DRQ  0x08        /* 資料已準備好，可以傳輸 */
#define ATA_SR_ERR  0x01        /* 發生錯誤 */

#define ATA_CMD_READ_SECTORS  0x20
#define ATA_CMD_WRITE_SECTORS 0x30
#define ATA_CMD_CACHE_FLUSH   0xE7

#define ATA_TIMEOUT 1000000     /* 輪詢次數上限，避免沒有磁碟時永遠卡住 */

/* 規格要求送出命令後等 400 ns 再讀狀態；讀 4 次替代狀態暫存器約需 400 ns */
static void ata_delay_400ns(void)
{
    for (int i = 0; i < 4; i++)
        inb(ATA_ALT_STATUS);
}

/* 等待 BSY 清除。成功回傳狀態值，逾時或沒有磁碟回傳 -1 */
static int ata_wait_not_busy(void)
{
    for (int i = 0; i < ATA_TIMEOUT; i++) {
        uint8_t status = inb(ATA_STATUS);
        if (status == 0xFF)             /* 匯流排浮接：這個通道沒有接磁碟 */
            return -1;
        if (!(status & ATA_SR_BSY))
            return status;
    }
    return -1;
}

/* 讀寫共用：等磁碟有空、送出 LBA 與命令，等到 DRQ = 1（可以傳資料） */
static int ata_start_command(uint32_t lba, uint8_t command)
{
    if (lba > 0x0FFFFFFF)               /* 28 位元 LBA 的上限（128 GB） */
        return -1;

    if (ata_wait_not_busy() < 0)
        return -1;

    /* 0xE0 = 1110 0000：bit 7、5 固定為 1，bit 6 = LBA 模式，bit 4 = 0 選主碟（master） */
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
    outb(ATA_SECTOR_CNT, 1);
    outb(ATA_LBA_LOW,  lba & 0xFF);
    outb(ATA_LBA_MID,  (lba >> 8) & 0xFF);
    outb(ATA_LBA_HIGH, (lba >> 16) & 0xFF);
    outb(ATA_COMMAND, command);
    ata_delay_400ns();

    /* 等待磁碟準備好傳輸資料 */
    int status = ata_wait_not_busy();
    if (status < 0 || (status & (ATA_SR_ERR | ATA_SR_DF)) || !(status & ATA_SR_DRQ))
        return -1;
    return 0;
}

int ata_read_sector(uint32_t lba, void *buf)
{
    if (ata_start_command(lba, ATA_CMD_READ_SECTORS) < 0)
        return -1;

    /* 資料 port 是 16 位元寬，512 bytes = 256 個 word */
    uint16_t *p = buf;
    for (int i = 0; i < SECTOR_SIZE / 2; i++)
        p[i] = inw(ATA_DATA);

    return 0;
}

int ata_write_sector(uint32_t lba, const void *buf)
{
    if (ata_start_command(lba, ATA_CMD_WRITE_SECTORS) < 0)
        return -1;

    const uint16_t *p = buf;
    for (int i = 0; i < SECTOR_SIZE / 2; i++)
        outw(ATA_DATA, p[i]);

    /* 清空磁碟的寫入快取，並等待完成 */
    outb(ATA_COMMAND, ATA_CMD_CACHE_FLUSH);
    ata_delay_400ns();
    int status = ata_wait_not_busy();
    if (status < 0 || (status & (ATA_SR_ERR | ATA_SR_DF)))
        return -1;
    return 0;
}
