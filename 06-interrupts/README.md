# 第 6 章：中斷描述表（IDT）與 CPU 例外

## 本章目標

建立 **IDT（Interrupt Descriptor Table）**，讓 CPU 發生例外（除以零、分頁錯誤…）時能跳到我們的處理程式，而不是直接重開機。這也是下一章處理硬體中斷、第 10 章處理系統呼叫的基礎。

## 功能

- 第 5 章的全部功能
- **新增**：IDT，設定 32 個 CPU 例外的處理入口
- **新增**：組合語言中斷入口（保存/還原暫存器），統一交給 C 函式 `interrupt_handler()`
- **新增**：例外處理：中斷點（int3）印訊息後繼續執行；其他例外印出暫存器後停機

## 與第 5 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/isr.asm` | 新增：32 個例外入口與共同處理流程 |
| `kernel/idt.c` / `idt.h` | 新增：IDT 建立與 C 語言中斷處理 |
| `kernel/x86.h` | 新增 `read_cr2()` |
| `kernel/main.c` | 初始化 IDT，並測試 int3 與除以零 |

## 檔案結構

```
06-interrupts/kernel/
├── isr.asm      中斷入口（組合語言）
├── idt.c / .h   IDT 與中斷處理（C）
└── ...          其餘同第 5 章
```

## 原理說明

### 中斷與例外

| 種類 | 來源 | 例子 |
|------|------|------|
| 例外（exception） | CPU 執行指令時發現問題 | 除以零、無效指令、分頁錯誤 |
| 硬體中斷（IRQ） | 外部裝置 | 計時器、鍵盤（第 7、8 章） |
| 軟體中斷 | `int n` 指令 | 系統呼叫（第 10 章） |

x86 有 256 個中斷向量。0 ~ 31 保留給 CPU 例外，例如 0 = 除以零、3 = 中斷點、13 = 一般保護錯誤、14 = 分頁錯誤。

沒有 IDT 時，例外找不到處理程式 → 引發「雙重錯誤」→ 還是找不到 → **三重錯誤（triple fault）**→ CPU 重置。這就是寫 OS 初期最常見的「一直重開機」。

### IDT 表項（64 位元，16 bytes）

```
offset[0:15] | selector | ist | type_attr | offset[16:31] | offset[32:63] | 保留
```

- `offset`：處理程式的位址（被拆成三段，歷史包袱）
- `selector`：處理程式所在的程式碼段（loader GDT 中的 64 位元段 `0x18`）
- `type_attr = 0x8E`：存在、DPL 0、64 位元**中斷閘**（進入時自動關閉中斷）

用 `lidt` 指令把 IDT 的位址和大小告訴 CPU。

### 中斷發生時的堆疊

CPU 自動推入 5 個值（部分例外會再多推一個錯誤碼），我們的入口再推入「錯誤碼（若 CPU 沒推就補 0）」、「向量號碼」與 15 個一般暫存器。最後堆疊的樣子正好對應 C 的 `struct interrupt_frame`：

```
低位址  r15 r14 ... rbx rax    ← isr_common 推入（RSP 指向這裡，作為參數傳給 C）
        vector error_code      ← 各入口推入
高位址  rip cs rflags rsp ss   ← CPU 推入
```

C 函式透過指標讀取（甚至修改）被中斷時的所有暫存器；`iretq` 返回時，修改過的值就會生效（第 10 章的系統呼叫回傳值就是這樣傳回去的）。

### 陷阱（trap）與錯誤（fault）

- **陷阱**（如 int3）：返回後從**下一個**指令繼續。
- **錯誤**（如除以零、分頁錯誤）：返回後**重新執行**出錯的指令。如果不修正原因就返回，會無限循環。所以本章遇到 int3 以外的例外就停機。

## 程式碼導讀

- `isr.asm`
  - `ISR_NOERR` / `ISR_ERR` 兩個巨集產生 32 個入口，差別只在是否補一個假錯誤碼。
  - `isr_common`：保存暫存器 → `call interrupt_handler` → 還原 → `add rsp, 16` → `iretq`。
  - `isr_stub_table`：入口位址陣列，方便 C 用迴圈填 IDT。
- `idt.c`
  - `idt_set_gate()`：填一個 IDT 表項。
  - `interrupt_handler()`：所有中斷的 C 入口。分頁錯誤時額外印出 CR2（出錯的位址）。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[kernel] IDT loaded.

[kernel] Test 1: executing int3...
[idt] Breakpoint (int3) at RIP=106c7, continuing...
[kernel] Back in kmain after int3.

[kernel] Test 2: dividing by zero...

!!! CPU EXCEPTION 0: Divide Error !!!          ← 紅底白字
  RIP=106f7  CS=18  RFLAGS=10046  ERR=0
  RAX=2a  RBX=0  RCX=0  RDX=0
  RSI=...  RDI=...  RBP=0  RSP=...
System halted.
```

（RIP 等數值會因編譯器版本而略有不同。）

## 動手試試

1. 用 `objdump -d build/kernel.elf` 找到印出的 RIP，確認它指向 `idiv` 指令。
2. 改成觸發無效指令：`__asm__ volatile("ud2");`，應看到 exception 6。
3. 觸發分頁錯誤：寫入 `*(volatile int *)0x80000000 = 1;`，看看 CR2 與錯誤碼。
