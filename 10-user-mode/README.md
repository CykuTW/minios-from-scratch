# 第 10 章：使用者模式（ring 3）與系統呼叫

## 本章目標

到目前為止，所有程式碼都跑在最高權限 ring 0，任何 bug 都能弄壞整個系統。本章讓程式跑在最低權限 **ring 3（使用者模式）**：它不能執行特權指令、不能存取核心記憶體，需要服務時只能透過**系統呼叫（system call）**請核心代勞。這是作業系統「保護」的核心概念。

## 功能

- 第 9 章的全部功能
- **新增**：核心自己的 GDT（含 ring 3 程式碼段 / 資料段）與 TSS
- **新增**：用 `iretq` 從 ring 0 進入 ring 3
- **新增**：`int 0x80` 系統呼叫：`exit`、`write`，並檢查使用者傳入的指標
- **新增**：載入使用者程式到虛擬位址 `0x40000000`（頁面設 USER 位元）
- **新增**：使用者程式發生例外時，核心只終止該程式而不會當機

## 與第 9 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/gdt.c` / `gdt.h` | 新增：GDT 與 TSS |
| `kernel/usermode.asm` | 新增：`enter_user_mode()` |
| `kernel/user.c` / `user.h` | 新增：載入與執行使用者程式 |
| `kernel/syscall.c` / `syscall.h` | 新增：系統呼叫分派 |
| `kernel/user_program.asm` | 新增：用 `incbin` 嵌入使用者程式 |
| `user/hello.asm` | 新增：第一個使用者程式 |
| `kernel/isr.asm` | 新增向量 128（`int 0x80`）入口 |
| `kernel/idt.c` | 改用新 GDT 的 `KERNEL_CS`；`0x80` 閘門 DPL = 3；處理使用者模式例外 |
| `Makefile` | 新增使用者程式的組譯規則 |

## 原理說明

### 特權等級

x86 有 4 個特權等級（ring 0 ~ 3），實際上只用 0（核心）與 3（使用者）。**目前特權等級（CPL）**就是 CS 選擇子的低 2 位元。ring 3 下：

- 執行 `cli`、`hlt`、`in` / `out`、載入 CR3 等特權指令 → 一般保護錯誤（#GP）
- 存取 **U/S 位元為 0** 的頁面 → 分頁錯誤（#PF）

### 新的 GDT

loader 的 GDT 只有 ring 0 的段，所以核心建立自己的 GDT：

| 選擇子 | 段 | DPL |
|--------|----|-----|
| `0x08` | 核心程式碼（64 位元） | 0 |
| `0x10` | 核心資料 | 0 |
| `0x18` | 使用者資料 | 3 |
| `0x20` | 使用者程式碼（64 位元） | 3 |
| `0x28` | TSS（16 bytes，佔兩格） | 0 |

使用時選擇子要加上 RPL：`0x18 | 3 = 0x1B`、`0x20 | 3 = 0x23`。

### TSS 與核心堆疊

ring 3 程式的堆疊不可信任（可能是任意值）。所以當中斷或系統呼叫把 CPU 從 ring 3 帶進 ring 0 時，CPU 會自動從 **TSS（Task State Segment）的 `rsp0`** 欄位載入一個可信任的核心堆疊。64 位元模式下，TSS 主要就剩這個用途。用 `ltr` 指令載入 TSS。

### 進入 ring 3：iretq

沒有「切到 ring 3」的指令，但 `iretq`（中斷返回）會從堆疊彈出 `RIP, CS, RFLAGS, RSP, SS`，若 CS 是 ring 3 的段，CPU 就降級執行。所以我們手工堆出這 5 個值再 `iretq`：

```
push 0x1B        ; SS     使用者資料段
push 使用者堆疊    ; RSP
push 0x202       ; RFLAGS（IF = 1，使用者模式下中斷保持開啟）
push 0x23        ; CS     使用者程式碼段
push 進入點       ; RIP
iretq
```

### 系統呼叫：int 0x80

```
ring 3:  mov rax, 1 (SYS_WRITE) / rdi = buf / rsi = len / int 0x80
           ↓ CPU：查 IDT[0x80]（DPL = 3 才允許 ring 3 觸發）、從 TSS.rsp0 換堆疊
ring 0:  isr128 → interrupt_handler → syscall_handler → sys_write
           ↓ 把回傳值寫到 frame->rax，iretq
ring 3:  rax = 回傳值
```

| 編號 | 名稱 | 參數 |
|------|------|------|
| 0 | `exit` | `rdi` = 結束碼 |
| 1 | `write` | `rdi` = 字串位址，`rsi` = 長度 |

**指標檢查**：`sys_write` 會確認 `buf` 整段落在「已對應」的使用者區域（程式區或堆疊區）內。若不檢查，使用者程式可以請核心幫它讀出核心記憶體，保護就形同虛設；若只檢查一個大範圍，指標落在中間沒對應的空洞時，核心存取它會發生分頁錯誤，而核心的例外會讓整個系統停機。檢查時也要小心加法溢位，所以 `in_region()` 寫成 `addr <= end && len <= end - addr`。

### 使用者空間

| 虛擬位址 | 內容 |
|----------|------|
| `0x40000000` ~ `0x4000FFFF` | 程式碼與資料（16 頁） |
| `0x401FC000` ~ `0x401FFFFF` | 堆疊（4 頁） |

這些頁面用第 9 章的 `paging_map_page()` 對應，並設 `PTE_USER`。核心的恆等映射（0 ~ 1 GB）沒有 USER 位元，所以 ring 3 碰不到核心。

還沒有檔案系統，所以使用者程式用 NASM 的 `incbin` 直接嵌入核心映像檔，核心再複製到 `0x40000000`。

## 程式碼導讀

建議閱讀順序：`gdt.c` → `usermode.asm` → `user.c` → `syscall.c` → `idt.c` 的修改 → `user/hello.asm`。

- `gdt.c`：`make_segment()` 產生描述子；TSS 描述子手工組合；`lretq` 技巧重新載入 CS。
- `user.c`：`user_run()` 對應頁面、複製程式、`enter_user_mode()`；`user_exit()` 印訊息後停機。
- `idt.c`：若例外發生時 `(frame->cs & 3) == 3`，代表是使用者程式的錯，呼叫 `user_exit(-1)`。
- `user/hello.asm`：印訊息、印出自己的 CPL（應為 3）、嘗試讓核心印核心記憶體（被拒）、最後直接讀核心記憶體（分頁錯誤）。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[kernel] GDT with user segments and TSS loaded.
[pmm] ...
[user] Jumping to ring 3 at 40000000...

Hello from user mode (ring 3)!
My current privilege level (CS & 3) is: 3
sys_write(kernel address) was rejected by the kernel (returned -1).
Now trying to read kernel memory at 0x10000 directly...

[kernel] User program caused exception 14 (Page Fault) at RIP=40000071
[kernel] Page fault address: 10000, error code: 5

[kernel] User program exited with code -1. System halted.
```

錯誤碼 5 = `101b`：頁面存在（bit 0）、讀取（bit 1 = 0）、發生在使用者模式（bit 2）。

## 動手試試

1. 在 `hello.asm` 中執行 `cli`，應該看到 exception 13（#GP）。
2. 把 `syscall.c` 的 `user_range_ok()` 檢查拿掉，看看使用者程式能不能印出核心的內容。
3. 把 `idt.c` 中 `0x80` 閘門的 `0xEE` 改成 `0x8E`（DPL 0），再執行看看。
