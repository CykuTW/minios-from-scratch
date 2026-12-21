# 第 13 章：檔案系統

## 本章目標

磁碟只認得「第幾個磁區」，但人想用「檔名」存取資料。**檔案系統**就是在磁碟上記錄「檔名 → 資料位置與大小」的對照表，並提供依檔名讀取的方法。本章設計一個極簡的唯讀檔案系統 **miniFS**：在主機上用工具把 `files/` 資料夾打包進磁碟映像檔，核心透過上一章的 ATA 驅動讀取，shell 則可以用 `ls` 與 `cat` 操作檔案。

## 功能

- 第 12 章的全部功能
- **新增**：miniFS 磁碟格式（`kernel/fs_format.h`），核心和建檔工具共用同一份定義
- **新增**：主機端建檔工具 `tools/mkfs.c`：把 `files/` 打包成 `build/fs.img`
- **新增**：核心檔案系統 `kernel/fs.c`：掛載（讀目錄）、依檔名尋找、依位移讀取
- **新增**：系統呼叫 `file_list(index, info)`、`file_read(name, offset, buf, len)`（第一個用到 4 個參數的系統呼叫）
- **新增**：Shell 命令 `ls`、`cat <file>`
- 移除：第 12 章的開機磁碟自我測試與 `data/sector128.txt`（LBA 128 改放檔案系統）

## 與第 12 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/fs_format.h` | 新增：miniFS 磁碟格式 |
| `kernel/fs.c` / `fs.h` | 新增：檔案系統 |
| `tools/mkfs.c` | 新增：主機端建檔工具 |
| `files/*` | 新增：要放進檔案系統的檔案 |
| `kernel/syscall.c` / `syscall.h` | 新增 `SYS_FILE_LIST`（8）、`SYS_FILE_READ`（9）；第 4 個參數用 R10 |
| `kernel/string.c` / `string.h` | 新增 `strcmp()` |
| `kernel/main.c` | 以 `fs_init()` 取代磁碟自我測試 |
| `user/ulib.c` / `ulib.h` | 新增 `syscall4()`、`file_list()`、`file_read()` |
| `user/shell.c` | 新增 `ls`、`cat` |
| `Makefile` | 編譯 mkfs、產生 fs.img、接到 LBA 128 |

## 原理說明

### miniFS 磁碟格式

```
LBA 128（miniFS 磁區 0）  目錄磁區
LBA 129 ~                檔案資料（每個檔案從新的磁區開始、連續存放）

目錄磁區（512 bytes）：
  offset 0    fs_header   magic = "MFS1"、file_count、保留
  offset 32   fs_entry[0] name[24]、start_sector、size
  offset 64   fs_entry[1]
  ...         最多 15 個
```

用 `disk 128` 可以直接在 shell 中看到這個目錄磁區：

```
000: 4d 46 53 31 03 00 00 00 ...    |MFS1............|   ← magic、3 個檔案
020: 68 65 6c 6c 6f 2e 74 78 74 ...  |hello.txt.......|   ← 檔名
030: ... 01 00 00 00 14 00 00 00    |................|   ← 起始磁區 1、大小 20 bytes
```

這是能運作的最簡設計，也正好凸顯真實檔案系統要解決的問題：

| miniFS 的限制 | 真實檔案系統的做法 |
|---------------|-------------------|
| 只能放 15 個檔案 | 目錄本身也是可以變大的檔案 |
| 沒有子目錄 | 目錄項可以指向另一個目錄 |
| 檔案必須連續存放，無法變大 | FAT 的串列、ext2 的 inode 區塊指標 |
| 唯讀 | 需要空閒空間管理（位元圖）與寫入邏輯 |

### 兩端共用的格式定義

磁碟格式要「寫的人」和「讀的人」一致。`fs_format.h` 只用到 `<stdint.h>`，所以主機上的 `mkfs.c`（一般 Linux 程式）和核心可以 `#include` 同一份檔案，`__attribute__((packed))` 確保兩邊的結構排列完全相同。

### 建置流程

```
tools/mkfs.c ──主機 gcc──> build/mkfs
files/*      ──build/mkfs──> build/fs.img

boot.bin + loader.bin + kernel.bin ──補 0 到 LBA 128──> + fs.img ──> os.img
```

在 `files/` 中新增、修改或刪除檔案後重新 `make`，檔案系統就會跟著更新。

### 讀取：檔案位移 → 磁碟磁區

`fs_read(file, offset, buf, len)` 把「檔案內第幾個 byte」換算成磁碟位置：

```
LBA         = FS_START_LBA + start_sector + offset / 512
磁區內位移   = offset % 512
```

讀出那個磁區後只複製需要的部分，跨磁區就迴圈處理下一個磁區。讀取長度會被限制在檔尾之前，讀到檔尾時回傳 0，讓 `cat` 知道該停了。

### 系統呼叫與安全

| 編號 | 名稱 | 參數 | 回傳 |
|------|------|------|------|
| 8 | `file_list` | `rdi` = 索引、`rsi` = `struct file_info *` | 0 成功，-1 沒有這個檔案 |
| 9 | `file_read` | `rdi` = 檔名、`rsi` = 位移、`rdx` = 緩衝區、`r10` = 長度 | 讀到的 bytes 數，0 = 檔尾，-1 = 找不到 |

第 4 個參數依照 Linux 的慣例放在 R10。GCC 的 inline assembly 沒有代表 R10 的限制字母，所以 `ulib.c` 用 `register uint64_t r10 __asm__("r10")` 指定。

使用者傳來的**檔名**是一個指標，核心不能直接拿來用：`copy_name_from_user()` 逐字確認位址在使用者空間內、長度不超過 24，再複製到核心的緩衝區後才使用。

## 程式碼導讀

建議閱讀順序：`kernel/fs_format.h` → `tools/mkfs.c` → `kernel/fs.c` → `kernel/syscall.c` → `user/shell.c` 的 `cmd_ls` / `cmd_cat`。

- `mkfs.c`：先寫一個空的目錄磁區佔位，依序寫入每個檔案（補 0 到磁區邊界）並記錄位置，最後 `fseek` 回開頭寫入真正的目錄。
- `fs.c`：`fs_init()` 讀目錄磁區並檢查 magic；`fs_find()` 線性搜尋檔名；`fs_read()` 換算磁區並複製。
- `shell.c`：`cat` 每次讀 256 bytes，直到回傳 0。

## 建置與執行

```sh
make run
```

### 預期畫面

建置時：

```
mkfs: hello.txt                   20 bytes at sector 1
mkfs: layout.txt                 210 bytes at sector 2
mkfs: readme.txt                 286 bytes at sector 3
```

開機後：

```
[fs] miniFS mounted at LBA 128: 3 files
[kernel] Starting shell (...) in user mode...

miniOS> ls
  hello.txt               20 bytes
  layout.txt              210 bytes
  readme.txt              286 bytes
3 files, 516 bytes
miniOS> cat hello.txt
Hello, file system!
miniOS> cat nope
cat: nope: no such file
```

> 注意：VGA 文字模式只能顯示 ASCII（與 CP437 符號），檔案內容請使用英文。

## 動手試試

1. 在 `files/` 新增一個超過 512 bytes 的檔案，`make run` 後用 `cat` 與 `disk` 觀察它跨越多個磁區。
2. 新增 `size <file>` 命令（提示：用 `file_list` 找到同名的檔案）。
3. 讓 `fs_find()` 不分大小寫。
4. 延伸：做成**可寫入**的檔案系統。需要 `ata_write_sector()`、目錄寫回磁碟、記錄下一個空閒磁區，以及 `file_write` 系統呼叫與 `write <file> <text>` 命令。
