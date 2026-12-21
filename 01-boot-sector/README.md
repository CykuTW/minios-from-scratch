# 第 1 章：開機磁區（Boot Sector）

## 本章目標

寫出一個能被 BIOS 開機的最小程式：512 bytes 的開機磁區，用 BIOS 服務在螢幕上印出一行字，然後讓 CPU 停下來。

## 功能

- 能被 BIOS 辨識並開機的 MBR（Master Boot Record）
- 用 BIOS `int 0x10` 印出字串
- 停機（`hlt` 迴圈）

## 新增了什麼

這是第一章，從零開始。

## 檔案結構

```
01-boot-sector/
├── boot.asm    開機磁區程式（整個「作業系統」就這一個檔案）
└── Makefile
```

## 原理說明

### 電腦開機時發生了什麼

1. 按下電源後，CPU 從固定位址開始執行主機板上的 **BIOS** 韌體。此時 CPU 處於 **16 位元真實模式（Real Mode）**，這是為了相容 1978 年的 8086。
2. BIOS 做完硬體自我檢測（POST）後，依開機順序找開機磁碟，把它的**第一個磁區（512 bytes）**讀到記憶體位址 `0x7C00`。
3. 如果這 512 bytes 的最後兩個位元組是 `0x55 0xAA`（**開機簽章**），BIOS 就認定它是可開機的，跳到 `0x7C00` 開始執行。

所以「寫一個開機磁區」的條件只有兩個：剛好 512 bytes、結尾是 `0x55 0xAA`。

### 真實模式的定址：segment:offset

真實模式只有 16 位元暫存器，但可以定址 1 MB。做法是：

```
實體位址 = segment × 16 + offset
```

例如 `0x07C0:0x0000` 和 `0x0000:0x7C00` 都指向 `0x7C00`。本章把 DS、ES、SS 都設成 0，這樣 offset 就直接等於實體位址，最不容易搞混。

### BIOS 中斷服務

BIOS 在記憶體中留下了一組「函式庫」，透過軟體中斷 `int` 指令呼叫：

| 呼叫 | 功能 |
|------|------|
| `int 0x10, AH=0x0E` | 在游標位置印出 AL 中的字元（Teletype） |
| `int 0x13` | 讀寫磁碟（第 2 章使用） |
| `int 0x15, EAX=0xE820` | 查詢記憶體分佈（第 9 章使用） |

**BIOS 只能在真實模式下使用**，這是後面章節一個重要的限制。

## 程式碼導讀

`boot.asm` 的結構：

1. `[bits 16]`、`[org 0x7C00]`：告訴組譯器產生 16 位元程式碼，而且程式會被放在 `0x7C00`（標籤位址要從這裡算起）。
2. **初始化**：清空段暫存器、把堆疊設在 `0x7C00`（往下長，不會蓋到自己）。
3. **`print_string`**：用 `lodsb` 逐一讀取字元，呼叫 `int 0x10` 印出，遇到 0 結束。
4. **停機**：`hlt` 讓 CPU 休眠，外面包一個 `jmp` 迴圈（中斷會把 CPU 叫醒）。
5. **填充與簽章**：`times 510 - ($ - $$) db 0` 補 0 到 510 bytes，最後 `dw 0xAA55`。

## 建置與執行

```sh
make run          # 或 make run-curses 在終端機內執行
```

建置結果 `build/os.img` 剛好 512 bytes，可以用 `xxd build/os.img | tail -1` 確認結尾是 `55aa`。

### 預期畫面

```
SeaBIOS (version ...)
...
Booting from Hard Disk...
Hello from the boot sector!
CPU halted.
```

## 動手試試

1. 把結尾的 `dw 0xAA55` 改掉再開機，看看 BIOS 會怎麼說。
2. 改變 `int 0x10` 的用法：查詢 `AH=0x09`（可指定顏色），印出彩色的字。
3. 用 `ndisasm -b 16 -o 0x7C00 build/os.img | head -30` 反組譯，對照原始碼。
