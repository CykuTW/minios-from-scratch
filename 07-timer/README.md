# 第 7 章：硬體中斷 —— PIC 與 PIT 計時器

## 本章目標

讓硬體裝置可以「主動」通知 CPU。本章設定 **8259 PIC**（中斷控制器）並啟用 **8253/8254 PIT**（計時器），每 10 ms 產生一次計時器中斷，作為作業系統的「心跳」。

## 功能

- 第 6 章的全部功能
- **新增**：PIC 初始化，把 IRQ 0 ~ 15 重新對應到中斷向量 32 ~ 47
- **新增**：IRQ 處理機制：驅動程式用 `irq_register()` 註冊處理函式，處理完自動送 EOI
- **新增**：PIT 計時器驅動，100 Hz，提供 `timer_ticks()`
- **新增**：開啟中斷（`sti`），主迴圈用 `hlt` 等待中斷

## 與第 6 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/pic.c` / `pic.h` | 新增：PIC 驅動 |
| `kernel/timer.c` / `timer.h` | 新增：PIT 驅動 |
| `kernel/isr.asm` | 多 16 個 IRQ 入口（向量 32 ~ 47） |
| `kernel/idt.c` / `idt.h` | 新增 `irq_register()`，`interrupt_handler()` 分派 IRQ |
| `kernel/x86.h` | 新增 `sti()`、`io_wait()` |
| `kernel/main.c` | 初始化 PIC、計時器，開中斷，每秒印 uptime |

## 原理說明

### 硬體中斷的路徑

```
計時器 ─IRQ 0─┐
鍵盤   ─IRQ 1─┤          ┌─────┐
  ...         ├─> PIC ──>│ CPU │──查 IDT──> 處理程式 ──> 送 EOI 給 PIC
從 PIC ─IRQ 2─┘          └─────┘
```

傳統 PC 有兩顆 8259 PIC 串接（主 PIC 處理 IRQ 0~7，從 PIC 處理 IRQ 8~15，並接在主 PIC 的 IRQ 2 上）。

### 為什麼要重新對應（remap）

BIOS 把 IRQ 0 ~ 7 對應到向量 8 ~ 15，正好和 CPU 例外撞在一起（向量 8 是雙重錯誤！）。所以要重新初始化 PIC，把 IRQ 移到 32 ~ 47。初始化是依序寫入 4 個命令字（ICW1 ~ ICW4），ICW2 就是向量起始值。

### 中斷遮罩與 EOI

- **遮罩（IMR）**：PIC 資料 port 的每個 bit 代表一條 IRQ，1 = 不接收。我們先全部遮蔽，驅動程式初始化時再用 `pic_unmask()` 開啟自己那條。
- **EOI（End Of Interrupt）**：處理完要寫 `0x20` 到 PIC 命令 port，否則 PIC 不會再送同等級以下的中斷。

### PIT 計時器

PIT 以固定的 1,193,182 Hz 計數。設定除數 N 後，每數 N 次觸發一次 IRQ 0：

```
頻率 = 1193182 / N      →  100 Hz 時 N = 11931
```

### hlt 與中斷

`hlt` 讓 CPU 休眠到下一個中斷。主迴圈 `for (;;) { hlt(); ... }` 每 10 ms 被計時器叫醒一次，CPU 大部分時間都在休息，不會空轉。

### volatile

`ticks` 在中斷處理中被修改，主程式不知道。若不加 `volatile`，編譯器可能把它的值快取在暫存器裡，主程式就永遠看不到變化。

## 程式碼導讀

- `pic.c`：`pic_init()`（ICW1~4 + 遮罩）、`pic_unmask()`、`pic_send_eoi()`。
- `timer.c`：`timer_init()` 寫入模式命令 `0x36` 與除數，註冊 IRQ 0 處理函式。
- `idt.c`：`interrupt_handler()` 判斷向量 32 ~ 47 → 呼叫已註冊的處理函式 → 送 EOI。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[kernel] IDT loaded.
[kernel] PIC remapped: IRQ 0-15 -> vectors 32-47.
[kernel] PIT timer set to 100 Hz.
[kernel] Interrupts enabled.

[kernel] uptime: 1 s  (ticks = 100)
[kernel] uptime: 2 s  (ticks = 200)
...
```

## 動手試試

1. 把 `TIMER_HZ` 改成 1000，uptime 的速度會變嗎？ticks 呢？
2. 拿掉 `pic_send_eoi()`，觀察會發生什麼事（只會收到一次計時器中斷）。
3. 在計時器處理函式中，每 50 個 tick 切換螢幕右上角一個字元，做一個「旋轉游標」動畫。
