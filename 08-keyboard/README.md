# 第 8 章：PS/2 鍵盤驅動

## 本章目標

有了輸出（VGA）還需要輸入。本章處理 IRQ 1 的鍵盤中斷，把**掃描碼（scancode）**轉成 ASCII 字元，放進緩衝區讓程式讀取。做完這章，OS 就能和使用者互動了。

## 功能

- 第 7 章的全部功能
- **新增**：鍵盤中斷處理，讀取 port `0x60` 的掃描碼
- **新增**：掃描碼 → ASCII 轉換表（美式鍵盤），支援 Shift
- **新增**：環形緩衝區（ring buffer）與阻塞式 `keyboard_getchar()`
- **新增**：簡單的「打字機」程式，支援 Enter 與 Backspace

## 與第 7 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/keyboard.c` / `keyboard.h` | 新增：鍵盤驅動 |
| `kernel/main.c` | 初始化鍵盤，改成讀鍵盤、印字的迴圈 |

## 原理說明

### 掃描碼

鍵盤送來的不是字元，而是「哪一顆鍵被按下或放開」的編號。PC 預設的 Scancode Set 1：

| 動作 | 掃描碼 |
|------|--------|
| 按下 A | `0x1E`（make code） |
| 放開 A | `0x9E` = `0x1E | 0x80`（break code） |
| 按下左 Shift | `0x2A` |
| 放開左 Shift | `0xAA` |

所以「大寫 A」實際上是：`0x2A`（Shift 按下）→ `0x1E`（A 按下）→ `0x9E` → `0xAA`。驅動程式要自己記錄 Shift 的狀態，再查不同的表格。方向鍵等擴充鍵會先送 `0xE0` 前綴，本章直接忽略。

每次中斷**一定要讀 port `0x60`**，否則鍵盤控制器不會送出下一個掃描碼。

### 環形緩衝區：連接中斷與程式

按鍵隨時可能發生（中斷），但程式只在需要時才讀取。中間用一個環形緩衝區連接：

```
       中斷處理（寫入）           程式（讀出）
            │                         │
            ▼                         ▼
  [ ][ ][h][e][l][l][o][ ][ ]
              ↑tail       ↑head
```

- 寫入：放在 `head`，`head = (head + 1) % SIZE`
- 讀出：從 `tail` 拿，`tail = (tail + 1) % SIZE`
- `head == tail` 代表空的

只有一個寫入者（中斷）和一個讀取者（程式），各自只修改自己的索引，所以不需要鎖。

### 阻塞式讀取

`keyboard_getchar()` 在緩衝區為空時執行 `sti; hlt` 休眠，按鍵中斷會把 CPU 叫醒再檢查一次。CPU 等待輸入時幾乎不耗電。

## 程式碼導讀

- `keyboard.c`
  - `scancode_normal[]` / `scancode_shift[]`：兩張轉換表，索引就是掃描碼。
  - `keyboard_handler()`：讀掃描碼 → 更新 Shift 狀態 → 忽略放開事件 → 查表 → 放進緩衝區。
  - `keyboard_getchar()`：等到緩衝區有資料，取出一個字元。
- `main.c`：讀一個字、印一個字；Backspace 呼叫 `vga_putc('\b')`，但不允許刪到提示字元。

## 建置與執行

```sh
make run
```

點一下 QEMU 視窗讓它取得鍵盤焦點，然後開始打字。

### 預期畫面

```
[kernel] IDT, PIC, timer and keyboard initialized.
[kernel] Start typing! (Enter = new line, Backspace = delete)

> Hello World
  (11 chars, uptime 208 ticks)
> abcd
  (4 chars, uptime 244 ticks)
>
```

## 動手試試

1. 加入 Caps Lock 支援（掃描碼 `0x3A`）。
2. 在鍵盤中斷中印出原始的掃描碼（十六進位），實際觀察按下與放開的編碼。
3. 偵測 Ctrl（`0x1D`）並讓 Ctrl+L 清除螢幕。
