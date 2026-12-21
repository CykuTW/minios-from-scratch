# miniOS：從零開始寫 x86-64 作業系統

> 本專案的章節規劃、範例程式碼與說明文件皆由 Claude 生成。

這是一個**學習用**的作業系統教學專案。從 BIOS 開機的第一個 512 bytes 開始，一步步做到能在使用者模式下執行自己寫的 Shell、讀寫磁碟上的檔案系統、從磁碟載入程式，並讓多個行程以搶佔式多工同時執行。

- 架構：x86-64，傳統 BIOS 開機（MBR）
- 語言：組合語言（NASM）＋ C（GCC，獨立環境）
- 執行環境：QEMU
- 原則：每一章**只比上一章多一項關鍵功能**，每一章都能**單獨建置、單獨開機**。只保留必要的功能，不追求效能或完整度，以「看得懂」為第一優先。

## 章節總覽

| 章節 | 資料夾 | 新增的關鍵功能 | 執行結果 |
|------|--------|----------------|----------|
| 1  | [`01-boot-sector`](01-boot-sector/)     | 開機磁區（MBR），用 BIOS 印字 | 印出 Hello |
| 2  | [`02-disk-loading`](02-disk-loading/)   | 用 BIOS 讀磁碟，載入第二階段 loader | loader 印出訊息 |
| 3  | [`03-protected-mode`](03-protected-mode/) | GDT、A20，進入 32 位元保護模式 | 直接寫 VGA 記憶體印字 |
| 4  | [`04-long-mode`](04-long-mode/)         | 分頁表，進入 64 位元長模式 | 64 位元程式印字 |
| 5  | [`05-c-kernel`](05-c-kernel/)           | C 語言核心、VGA 驅動、`kprintf` | C 程式輸出格式化文字 |
| 6  | [`06-interrupts`](06-interrupts/)       | IDT，處理 CPU 例外 | 攔截 int3 與除以零 |
| 7  | [`07-timer`](07-timer/)                 | PIC 重新對應、PIT 計時器中斷 | 每秒印出 uptime |
| 8  | [`08-keyboard`](08-keyboard/)           | PS/2 鍵盤驅動 | 打字機：鍵盤輸入回顯 |
| 9  | [`09-memory`](09-memory/)               | E820 記憶體偵測、實體頁框配置器、分頁對應 | 配置記憶體、觸發分頁錯誤 |
| 10 | [`10-user-mode`](10-user-mode/)         | GDT/TSS、ring 3 使用者模式、`int 0x80` 系統呼叫 | 使用者程式被保護機制攔下 |
| 11 | [`11-shell`](11-shell/)                 | 使用者程式 Shell 與迷你 C 函式庫 | 可互動的命令列 Shell |
| 12 | [`12-disk-driver`](12-disk-driver/)     | ATA（IDE）硬碟驅動，核心自己讀磁碟 | `disk` 命令顯示任意磁區 |
| 13 | [`13-filesystem`](13-filesystem/)       | 唯讀檔案系統 miniFS 與建檔工具 | `ls`、`cat` 讀取檔案 |
| 14 | [`14-writable-fs`](14-writable-fs/)     | ATA 寫入、建立／覆寫／刪除檔案 | `write`、`rm`，重開機後檔案仍在 |
| 15 | [`15-exec`](15-exec/)                   | 可執行檔格式、`exec` 系統呼叫 | 從磁碟執行 `hello`、`wc` 等程式 |
| 16 | [`16-processes`](16-processes/)         | 行程表、每個行程獨立的位址空間（CR3） | 所有程式都在 `0x40000000`，彼此隔離 |
| 17 | [`17-multitasking`](17-multitasking/)   | 計時器驅動的搶佔式排程、阻塞式系統呼叫 | `counter &` 背景執行、`ps`、`kill` |

每章資料夾內都有 `README.md`，說明該章的功能、原理、程式碼導讀與練習。

整個系統從開機到 Shell 執行命令的程式碼流程，整理成文字流程圖放在 [BOOT_FLOW.md](BOOT_FLOW.md)。

## 環境準備

在 Debian / Ubuntu 上：

```sh
sudo apt install build-essential nasm qemu-system-x86
sudo apt install gdb          # 選用：要用 make debug / make gdb 除錯時才需要
```

需要的工具：`nasm`、`gcc`、`ld`、`objcopy`（binutils）、`make`、`qemu-system-x86_64`。
本專案在 GCC 15、NASM 3.01、QEMU 11 下測試過。

## 建置與執行

每一章都是獨立的，進入資料夾後：

```sh
cd 05-c-kernel
make            # 建置 build/os.img
make run        # 用 QEMU 開機（有圖形環境開一個視窗；沒有時自動改用終端機畫面）
make run-curses # 強制在終端機內開機（離開：按 Esc 再按 2 切到 QEMU 監控台，輸入 quit）
make clean      # 清除建置結果
```

第 5 章起另有 `make debug`（QEMU 暫停並等待 GDB）與 `make gdb`（另一個終端機連上去，停在 `kmain`）。

在最上層也可以一次處理全部章節：

```sh
make            # 建置所有章節
make clean      # 清除所有章節
```

## 比較章節之間的差異

因為每章只多一項功能，用 `diff` 看兩章的差異是很好的學習方式：

```sh
diff -ru 07-timer 08-keyboard
```

## 整體架構

> 逐步的程式碼執行流程圖（含每個函式、標籤與所屬章節）請見 **[BOOT_FLOW.md](BOOT_FLOW.md)**。

### 開機流程（第 17 章的完整版）

```
BIOS
 └─ 讀取 LBA 0 到 0x7C00，執行 boot.asm（16 位元真實模式）
     ├─ int 0x13 讀取 loader  → 0x8000
     ├─ int 0x13 讀取 kernel  → 0x10000
     └─ 跳到 loader.asm
         ├─ int 0x15 E820 取得記憶體分佈圖 → 0x5000
         ├─ 開 A20、載入 GDT、CR0.PE=1           → 32 位元保護模式
         ├─ 建立分頁表、CR4.PAE、EFER.LME、CR0.PG → 64 位元長模式
         └─ 跳到 kernel 的 _start（entry.asm）
             ├─ 清除 .bss、設定堆疊
             └─ kmain()（main.c）
                 ├─ gdt_init / idt_init / pic_init / timer_init / keyboard_init / pmm_init
                 ├─ fs_init：用 ATA 驅動讀取 LBA 128 的 miniFS 目錄
                 └─ process_start_shell：從 miniFS 載入 shell，建立第一個行程（自己的 CR3）
                     ──iretq──> ring 3 的 shell
                     <─int 0x80── 系統呼叫（ls、cat、write → 檔案系統 → ATA）
                                  spawn("wc") → 新行程：新位址空間，程式載入到它的 0x40000000
                                  wait / getchar / sleep → 行程 BLOCKED，排程器換下一個
                     <─計時器中斷（每 10 ms）── schedule()：換 CR3 + 換暫存器 → 下一個 READY 行程
```

### 磁碟映像檔配置

| LBA（磁區）| 內容 | 大小 |
|-----------|------|------|
| 0         | `boot.bin`（MBR） | 512 B |
| 1 ~ 4     | `loader.bin` | 2 KB |
| 5 ~ 100   | `kernel.bin`（第 5 章起） | 最多 48 KB |
| 128       | 測試資料磁區（第 12 章） | 512 B |
| 128 ~     | miniFS 檔案系統（第 13 章起，取代測試資料） | 依檔案而定（第 14 章起固定 1 MB） |

### 實體記憶體配置

| 位址 | 用途 | 出現章節 |
|------|------|----------|
| `0x1000` ~ `0x3FFF` | 分頁表 PML4 / PDPT / PD（恆等映射前 1 GB） | 4 |
| `0x5000` | E820 記憶體分佈圖 | 9 |
| `0x7C00` | MBR（往下是真實模式堆疊） | 1 |
| `0x8000` | loader | 2 |
| `0x10000` | 核心（程式碼、資料、.bss、核心堆疊） | 5 |
| `0x90000` | loader 的暫用堆疊 | 3 |
| `0xB8000` | VGA 文字模式顯示記憶體 | 1 |
| `0x100000`（1 MB）以上 | 交給實體頁框配置器（PMM）管理 | 9 |

### 虛擬記憶體配置（第 16 章起，每個行程各一份）

| 虛擬位址 | 用途 | 權限 |
|----------|------|------|
| `0` ~ `0x3FFFFFFF`（1 GB） | 恆等映射，核心使用（所有行程共用同一張 PD） | 僅 ring 0 |
| `0x40000000` ~ `0x4000FFFF` | 行程的程式碼與資料（從檔頭 `MXE1` 開始） | ring 3 可存取 |
| `0x401FC000` ~ `0x401FFFFF` | 行程的堆疊，最頂端 128 bytes 是命令列參數 | ring 3 可存取 |

第 10 ~ 15 章只有一份分頁表：使用者區域同上，第 15 章另外把磁碟上的程式放在 `0x40400000`、堆疊在 `0x405FC000` ~ `0x405FFFFF`。

## 刻意省略的東西

為了讓重點清楚，以下功能沒有實作，可以當作完成本教學後的延伸題目：

- 每個行程自己的核心堆疊（本專案只有一個核心堆疊，用「重新執行系統呼叫」處理阻塞）
- 行程間通訊（管線 pipe）、訊號（signal）、`fork`
- 檔案系統的子目錄與空間回收（miniFS 是單層目錄，空間只往後配置）
- ELF 等標準執行檔格式、動態連結
- 動態記憶體配置（`kmalloc` / `malloc`）
- 磁碟中斷與 DMA（ATA 驅動使用最簡單的輪詢 PIO）
- APIC、多處理器、UEFI 開機
- `syscall` / `sysret` 快速系統呼叫（本專案使用較直觀的 `int 0x80`）

## 參考資料

- [OSDev Wiki](https://wiki.osdev.org/)：寫作業系統最重要的社群資料庫
- Intel® 64 and IA-32 Architectures Software Developer's Manual，Volume 3（系統程式設計）
- AMD64 Architecture Programmer's Manual，Volume 2（System Programming）
