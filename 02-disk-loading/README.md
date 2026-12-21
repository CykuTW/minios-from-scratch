# 第 2 章：從磁碟載入第二階段載入器

## 本章目標

512 bytes 放不下一個作業系統。本章讓開機磁區（第一階段）用 BIOS 讀磁碟，把更大的**第二階段載入器（loader）**載入記憶體並跳過去執行。

## 功能

- 第 1 章的全部功能
- **新增**：用 BIOS `int 0x13, AH=0x42` 以 LBA 方式讀取磁區
- **新增**：兩階段開機：`boot.asm`（MBR）→ `loader.asm`（2 KB）

## 與第 1 章的差異

| 項目 | 第 1 章 | 第 2 章 |
|------|---------|---------|
| 程式檔 | `boot.asm` | `boot.asm` + `loader.asm` |
| 磁碟映像檔 | 512 B | 512 B + 2 KB |
| MBR 的工作 | 印字 | 讀磁碟、跳到 loader |

## 檔案結構

```
02-disk-loading/
├── boot.asm      第一階段：載入 loader
├── loader.asm    第二階段：印出訊息（之後的章節會在這裡做更多事）
└── Makefile
```

## 原理說明

### 磁碟映像檔配置

```
LBA 0      boot.bin    512 bytes   ← BIOS 自動載入到 0x7C00
LBA 1 ~ 4  loader.bin  2 KB        ← boot.asm 載入到 0x8000
```

**LBA（Logical Block Addressing）**就是「第幾個磁區」，從 0 開始編號。Makefile 只是用 `cat` 把兩個檔案接在一起，loader 就自然落在 LBA 1。

### 讀取磁碟：int 0x13, AH=0x42

舊式的 `AH=0x02` 要用 CHS（磁柱 / 磁頭 / 磁區）三個數字定位，換算很麻煩。擴充讀取 `AH=0x42` 直接用 LBA，只需要在記憶體準備一個 16 bytes 的 **DAP（Disk Address Packet）**：

| offset | 大小 | 內容 |
|--------|------|------|
| 0 | 1 | 封包大小（0x10） |
| 1 | 1 | 保留（0） |
| 2 | 2 | 要讀幾個磁區 |
| 4 | 2 | 目的地 offset |
| 6 | 2 | 目的地 segment |
| 8 | 8 | 起始 LBA |

然後 `DS:SI` 指向 DAP、`DL` = 磁碟編號、`AH = 0x42`，呼叫 `int 0x13`。失敗時 CF 旗標為 1。

### 開機磁碟編號

BIOS 跳到 `0x7C00` 時，`DL` 暫存器裝著開機磁碟的編號（第一顆硬碟是 `0x80`）。讀磁碟需要它，所以程式一開始就把它存起來。

## 程式碼導讀

- `boot.asm`
  - `read_sectors`：輸入「起始 LBA、磁區數、目的段落」，填好 DAP 後呼叫 BIOS。之後的章節也會用它載入核心。
  - 載入完成後 `jmp 0x0000:0x8000` 跳到 loader。
- `loader.asm`
  - `[org 0x8000]`：因為它會被放在 `0x8000`。
  - 印一行訊息後停機。檔案結尾補 0 到剛好 2048 bytes，與 boot.asm 讀取的磁區數一致。

## 建置與執行

```sh
make run
```

### 預期畫面

```
Booting from Hard Disk...
[boot] Loading loader from disk...
[loader] Hello from stage 2 loader at 0x8000!
```

## 動手試試

1. 把 `LOADER_SECTORS` 改成 100（但映像檔只有 5 個磁區），觀察讀取失敗時的錯誤訊息。
2. 把 loader 改載入到 `0x9000`：需要同時修改哪些地方？（提示：`LOADER_SEG`、`jmp` 目標、loader 的 `org`）
