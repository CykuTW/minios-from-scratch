# 第 14 章：可寫入的檔案系統

## 本章目標

第 13 章的 miniFS 只能讀。本章讓 ATA 驅動可以**寫入**磁區，miniFS 可以**建立、覆寫、刪除**檔案，而且資料直接寫回磁碟映像檔，**重新開機後仍然存在**。

## 功能

- 第 13 章的全部功能
- **新增**：`ata_write_sector()`：ATA 寫入命令（`0x30`）與快取清除（`0xE7`）
- **新增**：miniFS 標頭記錄總大小 `total_sectors` 與下一個空閒磁區 `next_free_sector`
- **新增**：`fs_write()`（建立或覆寫）、`fs_delete()`，以及把目錄寫回磁碟的 `save_directory()`
- **新增**：系統呼叫 `file_write(name, buf, len)`、`file_delete(name)`
- **新增**：Shell 命令 `write <file> <text>`、`rm <file>`
- **新增**：`make reset-disk`：丟掉寫入的變更，重新產生乾淨的磁碟映像檔

## 與第 13 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/ata.c` / `ata.h` | 讀寫共用 `ata_start_command()`；新增 `ata_write_sector()` |
| `kernel/x86.h` | 新增 `outw()` |
| `kernel/fs_format.h` | 標頭新增 `total_sectors`、`next_free_sector` |
| `tools/mkfs.c` | 填入新欄位，映像檔補 0 到 1 MB（2048 個磁區），留空間給新檔案 |
| `kernel/fs.c` / `fs.h` | 新增 `fs_write()`、`fs_delete()`、`save_directory()` |
| `kernel/syscall.c` / `syscall.h` | 新增 `SYS_FILE_WRITE`（10）、`SYS_FILE_DELETE`（11） |
| `user/ulib.c` / `ulib.h` | 新增 `file_write()`、`file_delete()` |
| `user/shell.c` | 新增 `write`、`rm` |
| `Makefile` | 新增 `reset-disk` |

## 原理說明

### ATA 寫入

和讀取幾乎一樣，差在命令與資料方向：

```
ata_start_command(lba, 0x30)    與讀取共用：等不忙 → 選碟、LBA → 送命令 → 等 DRQ
重複 256 次：outw(0x1F0, 資料)   CPU 把 512 bytes 送給磁碟
outb(0x1F7, 0xE7)                CACHE FLUSH：磁碟有寫入快取，要求它真的寫進碟片
等待 BSY = 0，檢查錯誤
```

### 空間配置

miniFS 的檔案必須存放在連續的磁區中。為了讓程式簡單，採用最直接的策略：

```
磁區：  0     1    2     3     4 ...    next_free_sector        total_sectors
      [目錄][hello][layout][readme]  ...  |←──── 尚未使用 ────→|
```

| 情況 | 做法 |
|------|------|
| 新檔案 | 從 `next_free_sector` 切一段，`next_free_sector` 往後移 |
| 覆寫，新內容所需磁區數 ≤ 原本的 | 直接寫在原位置 |
| 覆寫，新內容比較大 | 從 `next_free_sector` 切新的一段，舊空間就此浪費 |
| 刪除 | 只移除目錄項，空間不回收 |

這種「只往後長」的配置很容易理解，但空間會漸漸被浪費。真實的檔案系統用**空閒空間位元圖**（類似第 9 章的 PMM）記錄哪些區塊可用，並允許檔案分散存放（FAT 的串列、ext2 的區塊指標）。

### 寫入順序與一致性

`fs_write()` 一定**先寫資料，最後才寫目錄**：

```
1. 寫入資料磁區          ← 若在這裡斷電：目錄還是舊的，檔案系統完好（只是浪費一點空間）
2. 更新記憶體中的目錄
3. save_directory()      ← 這一步完成，新檔案才「生效」
```

如果反過來先寫目錄，斷電時目錄會指向還沒寫好的垃圾資料。這就是檔案系統「一致性（consistency）」問題的最簡單例子，真實系統用日誌（journaling）等技術處理。

### 刪除

刪除第 i 個目錄項時，把最後一個表項搬到第 i 格，檔案數減一，再寫回目錄。目錄中的順序因此可能改變，但不需要搬動一串表項。

### 資料存在哪裡

QEMU 把 `build/os.img` 當作硬碟。在 miniOS 中寫入的檔案會直接改到這個檔案，所以**關掉 QEMU 再 `make run`，檔案還在**。

但只要原始碼或 `files/` 有變動，`make` 就會重新產生 `os.img`，寫入的檔案也會消失。想主動回到初始狀態，執行 `make reset-disk`。

## 程式碼導讀

建議閱讀順序：`kernel/ata.c` 的 `ata_write_sector()` → `kernel/fs.c` 的 `fs_write()`、`fs_delete()` → `kernel/syscall.c` → `user/shell.c` 的 `cmd_write()`、`cmd_rm()`。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[fs] miniFS mounted at LBA 128: 3 files, 4/2048 sectors used
...
miniOS> write note.txt hello world
wrote 12 bytes to note.txt
miniOS> cat note.txt
hello world
miniOS> rm layout.txt
miniOS> ls
  hello.txt               20 bytes
  note.txt                12 bytes
  readme.txt              453 bytes
3 files, 485 bytes
```

關掉 QEMU，再 `make run` 一次，`note.txt` 仍然存在。

## 動手試試

1. 寫入一個檔案後，用 `disk 128` 觀察目錄磁區的 `next_free_sector`（offset 12）如何變化。
2. 新增 `append <file> <text>` 命令：先讀出舊內容，接上新文字再整個寫回。
3. 新增 `cp <src> <dst>` 命令。
4. 挑戰：把「只往後長」的配置改成空閒磁區位元圖，讓刪除的空間可以重複使用。
