# 第 12 章：ATA 硬碟驅動程式

## 本章目標

到目前為止，讀磁碟全靠開機時的 BIOS `int 0x13`。進入長模式之後 BIOS 就不能用了，核心想讀磁碟上的任何東西（例如下一章的檔案系統）都辦不到。本章為核心寫一個 **ATA（IDE）硬碟驅動程式**，讓核心自己讀取磁區。

## 功能

- 第 11 章的全部功能
- **新增**：ATA PIO 模式的磁區讀取 `ata_read_sector(lba, buf)`（28 位元 LBA、輪詢等待）
- **新增**：開機自我測試：讀 LBA 0 檢查開機簽章，讀 LBA 128 印出測試文字
- **新增**：系統呼叫 `disk_read(lba, buf)`
- **新增**：Shell 命令 `disk <lba>`：以十六進位 + ASCII 顯示任意磁區（hexdump）
- **新增**：使用者 `printf` 支援寬度與補 0（`%02x`），新增 `atoi`

## 與第 11 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/ata.c` / `ata.h` | 新增：ATA 驅動 |
| `kernel/x86.h` | 新增 `inw()`（16 位元 I/O 讀取） |
| `kernel/syscall.c` / `syscall.h` | 新增 `SYS_DISK_READ`（7） |
| `kernel/main.c` | 開機時執行磁碟自我測試 |
| `user/ulib.c` / `ulib.h` | 新增 `disk_read()`、`atoi()`；`printf` 支援寬度 |
| `user/shell.c` | 新增 `disk` 命令 |
| `data/sector128.txt` | 新增：放在 LBA 128 的測試資料 |
| `Makefile` | 把 `data/sector128.txt` 放到磁碟映像檔的 LBA 128 |

## 原理說明

### 為什麼不能再用 BIOS

BIOS 是 16 位元真實模式的程式，在長模式下無法呼叫。現代作業系統一律自己驅動硬體，BIOS 只負責把開機程式載入記憶體。

### ATA 與 PIO

ATA（又稱 IDE、PATA）是古老但簡單的硬碟介面，QEMU 的預設機型會把 `-drive` 指定的映像檔接成「主要通道（primary bus）的主碟（master）」。

**PIO（Programmed I/O）**：由 CPU 用 `in` 指令一次搬 2 bytes。速度慢，而且搬資料時 CPU 不能做別的事，但它不需要設定 DMA 或中斷，是最容易理解的方式。

### 暫存器（主要通道）

| Port | 讀取時 | 寫入時 |
|------|--------|--------|
| `0x1F0` | 資料（16 位元） | 資料 |
| `0x1F2` | | 磁區數 |
| `0x1F3` / `0x1F4` / `0x1F5` | | LBA 位元 0~7 / 8~15 / 16~23 |
| `0x1F6` | | 磁碟選擇 + LBA 位元 24~27 |
| `0x1F7` | **狀態** | **命令** |
| `0x3F6` | 替代狀態（讀了不影響控制器） | |

狀態位元：`BSY`（0x80，忙碌）、`DRQ`（0x08，資料準備好了）、`ERR`（0x01，錯誤）、`DF`（0x20，磁碟故障）。

### 讀一個磁區

```
1. 等待 BSY = 0
2. 0x1F6 ← 0xE0 | LBA[24:27]     （LBA 模式、主碟）
   0x1F2 ← 1                     （讀 1 個磁區）
   0x1F3..0x1F5 ← LBA[0:23]
3. 0x1F7 ← 0x20                  （READ SECTORS 命令）
4. 等待約 400 ns，再等待 BSY = 0，檢查 ERR / DF，確認 DRQ = 1
5. 從 0x1F0 讀 256 次 16 位元 = 512 bytes
```

本章用「輪詢（polling）」反覆讀狀態暫存器等待，沒有使用 IRQ 14 的磁碟中斷。輪詢迴圈有次數上限，並把狀態 `0xFF`（沒有接磁碟時匯流排浮接的值）視為錯誤，避免永遠卡住。

### 磁碟映像檔配置

```
LBA 0        boot.bin
LBA 1 ~ 4    loader.bin
LBA 5 ~ 100  kernel.bin（含嵌入的 shell）
LBA 101~127  （空白）
LBA 128      data/sector128.txt   ← 本章新增，給 ATA 驅動讀取的測試資料
```

下一章會把 LBA 128 換成檔案系統。

## 程式碼導讀

- `ata.c`：`ata_wait_not_busy()`、`ata_delay_400ns()`、`ata_read_sector()`，照著上面的流程寫。
- `main.c` 的 `disk_self_test()`：開機時讀 LBA 0 與 LBA 128。
- `syscall.c` 的 `sys_disk_read()`：確認使用者緩衝區有 512 bytes 都在使用者空間後，直接讀進去。
- `shell.c` 的 `cmd_disk()`：hexdump，一行 16 bytes，前後半各 256 bytes，中間按任意鍵繼續。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[ata] LBA 0 (boot sector) signature: 55 aa -> OK
[ata] LBA 128 says: Hello from disk sector 128! (read by the kernel ATA driver)
[kernel] Starting shell (...) in user mode...

miniOS> disk 0
000: fa 31 c0 8e d8 8e c0 8e d0 bc 00 7c fb 88 16 ...  |.1.........|....|
...
-- press any key for the second half --
...
1f0: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 55 aa |..............U.|
miniOS> disk 5000
disk: cannot read sector 5000
```

## 動手試試

1. `disk 0` 的第一個 byte `fa` 是什麼指令？對照 `boot/boot.asm` 的第一行。
2. `disk 5` 是核心的開頭，對照 `objdump -d build/kernel.elf | head` 的機器碼。
3. 修改 `data/sector128.txt` 後重新 `make run`，看看開機訊息的變化。
4. 實作 `ata_write_sector()`（命令 `0x30`，用 `outw` 寫 256 次，最後送 `0xE7` 清快取），為可寫入的檔案系統做準備。
