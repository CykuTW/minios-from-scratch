# 第 11 章：Shell

## 本章目標

完成本教學的目標：一個在**使用者模式**執行、用 **C 語言**寫成的互動式 **Shell**。Shell 透過系統呼叫取得鍵盤輸入、輸出文字、查詢系統資訊；它結束或當掉時，核心會重新啟動它。

## 功能

- 第 10 章的全部功能
- **新增**：系統呼叫 `getchar`、`clear`、`uptime`、`meminfo`、`reboot`
- **新增**：使用者程式結束或因例外被終止時，核心自動重新執行它
- **新增**：使用者程式的 C 語言開發環境：啟動碼 `crt0.asm`、連結腳本、迷你 C 函式庫 `ulib`
- **新增**：Shell：行編輯（退格）、命令解析、命令表

### Shell 命令

| 命令 | 說明 | 用到的系統呼叫 |
|------|------|----------------|
| `help` | 列出所有命令 | `write` |
| `echo <文字>` | 印出參數 | `write` |
| `clear` | 清除螢幕 | `clear` |
| `uptime` | 開機至今的時間 | `uptime` |
| `mem` | 剩餘實體記憶體 | `meminfo` |
| `crash` | 故意寫入核心記憶體，示範保護機制 | （觸發分頁錯誤） |
| `exit` | 結束 shell（核心會重新啟動它） | `exit` |
| `reboot` | 重新開機 | `reboot` |

## 與第 10 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/syscall.c` / `syscall.h` | 新增 5 個系統呼叫 |
| `kernel/user.c` | `user_exit()` 改成重新執行程式；頁面只對應一次，每次執行前清空 |
| `kernel/user_program.asm` | 改嵌入 `shell.bin` |
| `kernel/main.c` | 啟動 shell |
| `user/hello.asm` | 移除 |
| `user/crt0.asm`、`user/linker.ld` | 新增：使用者 C 程式的啟動碼與連結腳本 |
| `user/ulib.c` / `ulib.h` | 新增：迷你 C 函式庫 |
| `user/shell.c` | 新增：Shell |
| `Makefile` | 新增使用者 C 程式的編譯與連結 |

## 檔案結構

```
11-shell/
├── boot/
│   ├── boot.asm         MBR：載入 loader 與 kernel
│   └── loader.asm       E820、保護模式、長模式，跳到 kernel
├── kernel/
│   ├── entry.asm        核心進入點
│   ├── linker.ld        核心連結腳本（0x10000）
│   ├── main.c           kmain：初始化並啟動 shell
│   ├── vga.c/h          顯示驅動
│   ├── kprintf.c/h      格式化輸出
│   ├── string.c/h       記憶體/字串函式
│   ├── x86.h            CPU 指令包裝
│   ├── gdt.c/h          GDT 與 TSS
│   ├── idt.c/h          IDT 與中斷分派
│   ├── isr.asm          中斷入口
│   ├── pic.c/h          中斷控制器
│   ├── timer.c/h        計時器
│   ├── keyboard.c/h     鍵盤
│   ├── pmm.c/h          實體記憶體管理
│   ├── paging.c/h       分頁對應
│   ├── user.c/h         載入與執行使用者程式
│   ├── usermode.asm     進入 ring 3
│   ├── syscall.c/h      系統呼叫
│   └── user_program.asm 嵌入 shell.bin
├── user/
│   ├── crt0.asm         使用者程式啟動碼
│   ├── linker.ld        使用者程式連結腳本（0x40000000）
│   ├── ulib.c/h         迷你 C 函式庫
│   └── shell.c          Shell
└── Makefile
```

## 原理說明

### 使用者程式的 C 開發環境

和第 5 章的核心一樣，使用者程式也是「獨立環境」的 C，沒有標準函式庫，所以要自己準備：

- **`crt0.asm`**（C RunTime 0）：程式真正的進入點 `_start`，呼叫 `main()`，再用回傳值呼叫 `exit`。一般 Linux 程式的 `main` 也是被 libc 的啟動碼呼叫的。
- **`linker.ld`**：把程式放在 `0x40000000`，與核心的 `USER_BASE` 一致。
- **`ulib`**：系統呼叫包裝函式與 `printf`、`strcmp` 等。`printf` 先在緩衝區組好字串，再用一次 `write` 系統呼叫輸出，避免每個字元都陷入核心一次。

系統呼叫包裝用 inline assembly，把參數放進約定的暫存器後執行 `int $0x80`：

```c
__asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "D"(arg1), "S"(arg2) : "memory");
```

### 建置流程

```
user/*.c, crt0.asm ──> shell.elf (0x40000000) ──objcopy──> shell.bin
                                                              │ incbin
kernel/*.c, *.asm  ──────────────────────────────────> kernel.elf ──> kernel.bin
boot.bin + loader.bin + kernel.bin ──> os.img
```

### 阻塞式系統呼叫

`getchar` 系統呼叫在核心中呼叫 `keyboard_getchar()`。系統呼叫是經由「中斷閘」進入的，此時中斷是關閉的；`keyboard_getchar()` 會先 `sti` 再 `hlt`，讓鍵盤中斷能進來把 CPU 叫醒。

### 永不消失的 Shell

使用者程式呼叫 `exit` 或發生例外時，核心呼叫 `user_exit()` → `user_run()`：清空使用者空間、重新複製 shell、再次進入 ring 3。

此時我們其實還在中斷處理的半途中，那些未返回的核心堆疊框架怎麼辦？答案是直接丟棄：下次從 ring 3 進入核心時，CPU 又會從 TSS 的 `rsp0`（堆疊頂端）重新開始，所以核心堆疊不會越用越深。

### Shell 的運作

```
for (;;) {
    印出 "miniOS> "
    read_line()   逐字 getchar，自己處理退格與回顯
    execute()     切出命令名稱與參數 → 在命令表中找 → 呼叫對應函式
}
```

命令表 `commands[]` 是「名稱、函式指標、說明」的陣列，新增命令只需要寫一個函式並在表中加一行。

## 程式碼導讀

建議閱讀順序：`user/shell.c` → `user/ulib.c` → `user/crt0.asm` → `kernel/syscall.c` → `kernel/user.c`。

## 建置與執行

```sh
make run          # 點一下 QEMU 視窗再打字
make run-curses   # 或在終端機內執行
```

### 預期畫面

```
miniOS - Chapter 11: Shell
==========================
[pmm] ...
[kernel] Starting shell (... bytes) in user mode...

Welcome to miniOS shell! Type 'help' for a list of commands.
miniOS> help
Available commands:
  help    - show this help
  echo    - print the arguments
  clear   - clear the screen
  uptime  - show time since boot
  mem     - show free physical memory
  crash   - touch kernel memory (kernel will kill the shell)
  exit    - exit the shell (kernel will restart it)
  reboot  - reboot the computer
miniOS> echo Hello   miniOS
Hello   miniOS
miniOS> uptime
up 0 min 3 s  (304 ticks)
miniOS> mem
free physical memory: 32458 pages (129832 KB)
miniOS> foo
foo: command not found (try 'help')
miniOS> crash
writing to kernel memory at 0x10000...

[kernel] User program caused exception 14 (Page Fault) at RIP=4000002e
[kernel] Page fault address: 10000, error code: 7
[kernel] User program exited with code -1. Restarting it...

Welcome to miniOS shell! Type 'help' for a list of commands.
miniOS>
```

## 動手試試

1. 新增一個 `color` 命令：需要新的系統呼叫 `SYS_SETCOLOR`，在核心呼叫 `vga_set_color()`。
2. 新增 `ticks` 命令，每按一次 Enter 印一次 uptime，按 `q` 離開。
3. 讓 `echo` 支援 `$UPTIME` 變數替換。
4. 延伸方向：
   - **檔案系統**：見第 12、13 章（ATA 硬碟驅動與 miniFS）。
   - **執行多個程式**：嵌入多個使用者程式，新增 `run <name>` 命令與 `exec` 系統呼叫。
   - **多工**：利用計時器中斷保存/切換暫存器，同時執行多個使用者程式。
