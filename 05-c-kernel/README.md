# 第 5 章：C 語言核心

## 本章目標

組合語言適合開機，但不適合寫整個作業系統。本章讓 MBR 也載入一個用 **C 語言**寫的核心，loader 進入長模式後跳進去執行，並為核心寫出第一個驅動程式：**VGA 文字模式顯示驅動**與格式化輸出函式 `kprintf`。

## 功能

- 第 4 章的全部功能
- **新增**：MBR 從磁碟載入核心到 `0x10000`
- **新增**：loader 進入長模式後跳到核心
- **新增**：C 語言核心的建置方式（獨立環境編譯、連結腳本、轉純二進位）
- **新增**：核心進入點 `entry.asm`（清 .bss、設堆疊、呼叫 `kmain`）
- **新增**：VGA 驅動（換行、退格、捲動、硬體游標、顏色）
- **新增**：`kprintf`（`%c %s %d %u %x %p`、`l` 修飾、補 0 寬度）

## 與第 4 章的差異

| 檔案 | 變化 |
|------|------|
| `boot/boot.asm` | 多載入核心（LBA 5 起、96 個磁區）到 `0x10000` |
| `boot/loader.asm` | 進入長模式後不再印字，改為 `jmp 0x10000` |
| `kernel/*` | 全部新增 |
| `Makefile` | 新增 C 編譯、連結、映像檔組裝流程 |

## 檔案結構

```
05-c-kernel/
├── boot/
│   ├── boot.asm       MBR：載入 loader 與 kernel
│   └── loader.asm     進入長模式，跳到 kernel
├── kernel/
│   ├── entry.asm      核心進入點 _start
│   ├── linker.ld      連結腳本：核心從 0x10000 開始
│   ├── main.c         kmain()
│   ├── vga.c / .h     VGA 文字模式驅動
│   ├── kprintf.c / .h 格式化輸出
│   ├── string.c / .h  memset / memcpy / strlen
│   └── x86.h          inb / outb / hlt 等 CPU 指令包裝
└── Makefile
```

## 原理說明

### 獨立環境（freestanding）的 C

平常寫的 C 程式跑在作業系統上，有 libc（`printf`、`malloc`…）可用，由 libc 的啟動碼呼叫 `main`。核心沒有這些，所以：

- 用 `-ffreestanding` 編譯：不假設有標準函式庫。只剩 `<stdint.h>`、`<stddef.h>`、`<stdarg.h>` 這類編譯器內建的標頭可用。
- 自己寫進入點 `_start`（`entry.asm`），自己準備堆疊、清 `.bss`。
- 自己提供 `memset`、`memcpy`：即使沒有呼叫，GCC 也可能自動產生對它們的呼叫（例如初始化大型區域變數）。

Makefile 中每個編譯參數的用途都有註解，最重要的是 `-mno-red-zone`：x86-64 ABI 允許函式使用堆疊指標下方 128 bytes（red zone）而不移動 `rsp`，但中斷發生時 CPU 會直接把資料推到 `rsp` 下方，把 red zone 蓋掉。核心必須關閉它。

### 從 C 原始碼到可開機的映像檔

```
*.c  ──gcc──>  *.o  ┐
*.asm ─nasm─>  *.o  ┴─ld (linker.ld)─> kernel.elf ─objcopy─> kernel.bin（純二進位）

boot.bin + loader.bin + kernel.bin ──cat──> os.img
```

- **連結腳本** `linker.ld` 決定核心的起始位址（`0x10000`，必須與 boot.asm 的載入位址相同），並把 `.text.entry` 放在最前面，確保 `0x10000` 就是 `_start`。
- **`kernel.elf`** 保留符號資訊，給 GDB 除錯用；**`kernel.bin`** 是去掉 ELF 標頭的純機器碼，MBR 直接把它讀進記憶體。
- `.bss` 不會出現在 `kernel.bin` 中，所以 `entry.asm` 必須自己把它清零（`__bss_start` / `__bss_end` 由連結腳本提供）。

### VGA 驅動

延續第 3 章的 `0xB8000`，用 C 包裝成 `vga_putc()`：記錄游標的列與行，處理 `\n`、`\b`、自動換行與捲動。**硬體游標**（閃爍的底線）要透過 VGA 控制器的 I/O port `0x3D4` / `0x3D5` 設定，這是第一次在 C 中使用 `outb`。

## 程式碼導讀

建議閱讀順序：`entry.asm` → `linker.ld` → `main.c` → `vga.c` → `kprintf.c`。

- `x86.h`：用 GCC inline assembly 包裝 `inb` / `outb` / `hlt` / `cli`。C 語言無法直接表達這些指令。
- `kprintf.c`：用 `<stdarg.h>` 處理可變參數；`print_number` 把數字轉成任意進位的字串。

## 建置與執行

```sh
make run          # 執行
make debug        # 另開終端機執行 make gdb，可在 kmain 中斷、單步執行（需安裝 gdb）
```

建置時會顯示核心大小，例如 `kernel.bin: 2769 / 49152 bytes`。

### 預期畫面

```
miniOS - Chapter 5: C kernel
==============================

Hello from C! kmain() is at 0x00000000000104f0
kprintf test: dec=1234 neg=-56 hex=0xbeef pad=[0000002a] str=ok char=Z

VGA colors: ################       ← 16 種顏色

Kernel finished. Halting.
```

## 動手試試

1. 在 `kmain` 印 30 行文字，確認捲動功能正常。
2. 執行 `objdump -d build/kernel.elf | head -30`，確認 `0x10000` 是 `_start`。
3. 拿掉 `entry.asm` 清 `.bss` 的部分，宣告一個全域陣列並印出它的內容，看看是否還是 0（在 QEMU 中可能剛好是 0，這是「碰巧正確」的危險例子）。
