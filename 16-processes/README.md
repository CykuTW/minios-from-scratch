# 第 16 章：行程與獨立的位址空間

## 本章目標

第 15 章的 shell 和程式共用同一套分頁表，所以：程式必須放在不同的位址，而且**程式可以任意改寫 shell 的記憶體**。本章引入**行程（process）**的概念，讓每個行程都有**自己的分頁表（自己的 CR3）**：

- 所有程式（包括 shell）都連結到同一個位址 `0x40000000`，彼此卻完全隔離
- 核心用**行程表**記錄每個行程的狀態
- shell 也改成從檔案系統載入，成為第一個行程

本章仍是**單工**：同一時間只有一個行程在執行（下一章才做多工）。

## 功能

- 第 15 章的全部功能
- **新增**：每個行程一套分頁表：建立 `paging_create_address_space()`、釋放 `paging_destroy_address_space()`
- **新增**：行程控制區塊（PCB）與行程表 `processes[]`
- **新增**：`enter_user_frame()`：用 PCB 中保存的暫存器進入 ring 3
- **新增**：shell 從檔案系統載入；可以執行 `shell` 開一個子 shell
- **新增**：系統呼叫 `getpid()`
- **移除**：`kernel/user.c`、`kernel/user_program.asm`（shell 不再嵌入核心）、`user/programs/linker.ld`（所有程式共用 `user/linker.ld`）

## 與第 15 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/process.c` / `process.h` | 新增（取代 `user.c` / `user.h`）：行程表、建立/切換/結束行程 |
| `kernel/paging.c` / `paging.h` | 所有函式多一個 `pml4` 參數；新增建立/釋放位址空間、`paging_get_phys()` |
| `kernel/usermode.asm` | `enter_user_mode()` 改為 `enter_user_frame(frame)` |
| `kernel/x86.h` | 新增 `write_cr3()` |
| `kernel/syscall.c` / `syscall.h` | 使用者區域只剩一組；`exec` 改呼叫 `process_exec()`；新增 `SYS_GETPID`（13） |
| `kernel/idt.c` | 使用者例外改呼叫 `process_exit()` |
| `kernel/main.c` | 改用 `process_start_shell()` |
| `user/linker.ld` | 所有程式共用，全部連結到 `0x40000000` |
| `user/shell.c` | 歡迎訊息顯示 pid；處理 `EXEC_ERR_NO_PROC` |
| `user/programs/hello.c` | 顯示自己的 pid |
| `Makefile` | shell 也編譯成程式放進檔案系統，不再 `incbin` |

## 原理說明

### 位址空間

```
            行程 1（shell）                    行程 2（wc）
CR3 ──> PML4 ─> PDPT ┬─[0]─> 核心 PD ◄─────────[0]─┬ PDPT <─ PML4 <── CR3
                     │       （共用：0~1 GB）        │
                     └─[1]─> PD ─> PT              PT <─ PD <─[1]─┘
                                   │                │
                 0x40000000 ──> 實體頁框 0x105000    實體頁框 0x13A000 <── 0x40000000
```

- 每個行程有自己的 PML4、PDPT，以及使用者區域的 PD、PT 和頁框。
- **核心的部分（PDPT[0]，0 ~ 1 GB 恆等映射）大家共用同一張 PD**。所以不管 CR3 是哪個行程，核心的程式碼與資料都在原位，中斷和系統呼叫都能照常處理。核心頁面沒有 USER 位元，ring 3 仍然碰不到。
- 切換位址空間只要寫入 CR3。寫入 CR3 同時會清空 TLB（分頁快取）。

### 行程控制區塊（PCB）

```c
struct process {
    int pid;
    enum process_state state;           /* UNUSED / RUNNING / WAITING */
    char name[24];
    uint64_t pml4;                      /* 位址空間（CR3） */
    struct interrupt_frame frame;       /* 不在執行時，保存它的所有暫存器 */
    struct process *parent;
};
```

一個行程 = **位址空間** + **暫存器**。不在執行的行程，它的暫存器存在 `frame` 裡，格式和中斷發生時堆疊上的框架完全相同。

### 建立行程（`process_create()`）

```
1. fs_find() 找到檔案，檢查大小與魔術數字 "MXE1"
2. 行程表中找一格 UNUSED
3. paging_create_address_space()：新的 PML4 + PDPT，PDPT[0] 指向核心的 PD
4. 對應 0x40000000 起 16 頁、0x401FC000 起 4 頁（新頁框已清零）
5. 載入檔案、複製參數 —— 注意：新位址空間還不是目前的 CR3！
   直接寫 0x40000000 會寫到「目前行程」。所以用 paging_get_phys() 查出
   每一頁的實體位址，透過核心的恆等映射寫進去。
6. 填寫 frame：RIP = 0x40000010、CS/SS = 使用者段、RFLAGS = 0x202、
   RSP = 參數下方、RDI = 參數位址
```

### 進入行程（`enter_user_frame()`）

PCB 中的 `frame` 和中斷時堆疊上的格式相同，所以「讓行程開始執行」只要：把 RSP 指向 `frame`，然後走一遍 `isr_common` 的後半段（pop 所有暫存器 → 丟掉向量與錯誤碼 → `iretq`）。

### exec 與 exit

```
exec（shell → wc）                         exit（wc 結束）
 ├─ process_create("wc")                   ├─ write_cr3(KERNEL_PML4)   ← 先離開要拆掉的位址空間
 ├─ shell->frame = *frame（保存）           ├─ paging_destroy_address_space(wc)
 ├─ shell->state = WAITING                 ├─ wc 的 PCB 設回 UNUSED
 ├─ write_cr3(wc->pml4)                    ├─ write_cr3(shell->pml4)
 └─ *frame = wc->frame                     ├─ *frame = shell->frame
    → iretq 進入 wc                         └─ frame->rax = 結束碼 → iretq 回到 shell
```

「切換行程」的本質就是：**換 CR3 + 換暫存器**。

**釋放位址空間**時只走使用者的部分（PDPT[1] 以後），把頁框、PT、PD、PDPT、PML4 都還給 PMM；PDPT[0] 是共用的核心 PD，絕對不能釋放。

## 程式碼導讀

建議閱讀順序：`kernel/paging.c`（建立/釋放位址空間）→ `kernel/process.c`（`process_create`、`process_exec`、`process_exit`）→ `kernel/usermode.asm`。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[kernel] Loading 'shell' from the file system as the first process...

Welcome to miniOS shell (pid 1)! Type 'help' for a list of commands.
miniOS> hello a b
Hello from a program loaded from disk! I am process 2.
  main() is at 0x40000960 -- the shell uses these same addresses,
  but in a different address space (different page tables).
  arguments: "a b"
miniOS> shell
Welcome to miniOS shell (pid 3)! Type 'help' for a list of commands.
miniOS> exit
bye!
miniOS> mem
free physical memory: 32456 pages (129824 KB)
```

執行再多程式，`mem` 顯示的剩餘記憶體都不會變少：每個行程結束時，它的整個位址空間都被回收了。

## 動手試試

1. 寫一個程式去改寫 `0x40001000` 的內容，執行後確認 shell 完全不受影響（第 15 章做同樣的事會破壞 shell）。
2. 在 `process_create()` 中印出新行程的 CR3 與第一個頁框的實體位址，觀察不同行程的差異。
3. 把 `paging_destroy_address_space()` 的呼叫拿掉，反覆執行程式後用 `mem` 觀察記憶體洩漏。
4. 執行 `shell` 好幾層，再一層一層 `exit` 回來，觀察 pid 的變化。
