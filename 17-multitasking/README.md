# 第 17 章：搶佔式多工

## 本章目標

讓**多個行程同時執行**。計時器每 10 ms 中斷一次，核心就把 CPU 交給下一個行程（**搶佔式多工，preemptive multitasking**），即使行程從不主動讓出 CPU 也一樣。等待輸入或睡眠的行程不再佔用 CPU。shell 可以把程式放到**背景**執行，同時繼續接受命令。

## 功能

- 第 16 章的全部功能
- **新增**：排程器 `schedule()`：輪流（round-robin）、每個計時器中斷切換一次
- **新增**：行程狀態 READY / RUNNING / BLOCKED / ZOMBIE；全部都在等的時候閒置（`hlt`）
- **新增**：阻塞式系統呼叫：`getchar` 沒有按鍵、`wait` 子行程未結束、`sleep` 時，行程進入 BLOCKED
- **新增**：系統呼叫 `spawn`、`wait`、`sleep`、`ps`、`kill`；`exec` 改為使用者函式庫中的 `spawn + wait`
- **新增**：Shell：`命令 &` 背景執行、`ps`、`kill <pid>`、`sleep <秒>`
- **新增**：示範程式 `counter`（每秒印一次）、`spin`（純計算、從不讓出 CPU）

## 與第 16 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/process.c` / `process.h` | 新增排程器、行程狀態、`spawn` / `wait` / `sleep` / `kill` / `ps`；`exec` 拆成 `spawn` + `wait` |
| `kernel/idt.c` | 計時器中斷打斷 ring 3 時呼叫 `schedule()` |
| `kernel/keyboard.c` / `keyboard.h` | `keyboard_getchar()`（會等待）改為不等待的 `keyboard_read_char()` 與 `keyboard_has_char()` |
| `kernel/syscall.c` / `syscall.h` | `SYS_EXEC` 改為 `SYS_SPAWN`（12）；新增 `SYS_WAIT`（14）、`SYS_SLEEP`（15）、`SYS_PS`（16）、`SYS_KILL`（17） |
| `user/ulib.c` / `ulib.h` | 新增 `spawn`、`wait`、`sleep_ticks`、`ps`、`kill`；`exec()` = `spawn` + `wait` |
| `user/shell.c` | `&` 背景執行、`ps`、`kill`、`sleep` |
| `user/programs/counter.c`、`spin.c` | 新增 |

## 原理說明

### 行程狀態

```
        spawn                 排程器選中
   ──────────> READY ─────────────────────> RUNNING ──── exit / 當掉 / kill ───> ZOMBIE
                 ▲  <───────────────────────  │                                  │
                 │     計時器中斷（時間片用完）   │ getchar 沒按鍵、wait、sleep          │ 父行程 wait
                 │                             ▼                                  ▼
                 └────── 等的事情發生了 ────── BLOCKED                           UNUSED
```

| 狀態 | 意義 |
|------|------|
| READY | 可以執行，在等 CPU |
| RUNNING | 正在 CPU 上執行（同一時間只有一個） |
| BLOCKED | 在等某件事：按鍵（`waiting_keyboard`）、子行程（`waiting_pid`）、時間（`wake_tick`） |
| ZOMBIE | 已結束，資源已釋放，只剩結束碼等父行程用 `wait` 取走 |

### 切換行程：把框架換掉

所有從 ring 3 進入核心的路徑（中斷、系統呼叫、例外）都會在核心堆疊上留下一份 `struct interrupt_frame`，裡面是該行程的全部暫存器。`schedule(frame)` 只做三件事：

```
1. current->frame = *frame          保存目前行程（RUNNING → READY）
2. next = 下一個 READY 的行程        round-robin：從目前這格的下一格開始找
3. write_cr3(next->pml4)            換位址空間
   *frame = next->frame             換暫存器
```

中斷處理返回時，`isr_common` 還原的就是 `next` 的暫存器，`iretq` 就進入了 `next`。

### 搶佔

```c
/* idt.c：硬體中斷處理完、送出 EOI 之後 */
if (irq == 0 && (frame->cs & 3) == 3)
    schedule(frame);
```

- 只有計時器中斷才排程，每 10 ms 一次，這就是每個行程的**時間片（time slice）**。
- 只在打斷 **ring 3** 時排程。打斷的是核心本身（例如排程器閒置時）就直接返回。
- EOI 必須在排程**之前**送出：排程器可能進入閒置等待下一個中斷，沒送 EOI 就等不到了。

`spin` 程式只做計算，從不呼叫 `sleep`，但同時在背景跑兩個，輸出會 `ABABAB…` 交錯，shell 也照樣能用，這就是「搶佔」。

### 只有一個核心堆疊：「重新執行系統呼叫」

真實的作業系統通常每個行程有自己的核心堆疊，行程可以在核心裡「睡著」。本專案為了簡單只有一個核心堆疊（TSS.rsp0），核心處理完就離開，堆疊上不保留任何行程的狀態。所以「現在做不完」的系統呼叫用這個技巧：

```
getchar，但鍵盤緩衝區是空的：
  frame->rip -= 2               ← 倒退到 int 0x80（機器碼 CD 80，2 bytes）
  current->waiting_keyboard = 1
  current->state = BLOCKED
  schedule(frame)               ← 去執行別的行程

按下按鍵 → 排程器發現 keyboard_has_char() → 這個行程改回 READY
輪到它時，它從 int 0x80 重新開始 → 這次有按鍵了 → 正常回傳字元
```

RAX（系統呼叫編號）與 RDI 等參數都保存在 frame 中，所以重新執行時參數完全相同。`wait` 也用同樣的方法。`sleep` 不需要重新執行：直接把回傳值 0 寫進 frame，睡醒後從 `int 0x80` 之後繼續。

### 閒置

如果所有行程都是 BLOCKED（例如只有 shell 在等按鍵），`schedule()` 會：

```
for (;;) {
    喚醒等待條件已成立的行程
    找到 READY 的？→ 跳出
    sti; hlt; cli          ← 開中斷睡覺，計時器或鍵盤中斷會叫醒 CPU
}
```

閒置時發生的中斷是在核心中發生的（CS 的 RPL = 0），不會觸發排程，只會更新 tick 數或鍵盤緩衝區。

### spawn、wait 與 exec

| 呼叫 | 作用 |
|------|------|
| `spawn(name, args, flags)` | 建立 READY 的新行程，立刻回傳 pid，呼叫者繼續執行 |
| `wait(pid)` | 子行程還在跑 → BLOCKED；已是 ZOMBIE → 取走結束碼、回收 PCB |
| `exec(name, args)` | 使用者函式庫：`spawn` + `wait`，也就是前景執行 |

把「建立」與「等待」分開，才有辦法做背景執行：shell 對 `counter &` 只 `spawn` 不 `wait`。Unix 的 `fork` / `exec` / `wait` 也是同樣的分工。

**背景行程**用 `SPAWN_DETACHED` 建立，沒有父行程。它結束時沒有人會 `wait`，所以核心直接回收，並印出 `[pid name finished, exit code N]`。父行程先結束的子行程也一樣（變成「孤兒」）。

### ZOMBIE 是什麼

行程結束時，位址空間立刻釋放，但父行程可能還沒呼叫 `wait`。PCB 先保留著，只存結束碼，這就是 ZOMBIE。父行程 `wait` 取走結束碼後，PCB 才回到 UNUSED。

## 程式碼導讀

建議閱讀順序：`kernel/idt.c`（排程的觸發點）→ `kernel/process.c` 的 `schedule()`、`process_block()`、`process_wait_keyboard()`、`process_wait()`、`terminate()` → `user/ulib.c` 的 `exec()` → `user/shell.c` 的 `execute()`。

## 建置與執行

```sh
make run
```

### 預期畫面

```
miniOS> counter 5 &
[2] counter started in background
miniOS> [counter pid 2] 1/5
[counter pid 2] 2/5
ps
  PID  PPID  STATE    NAME
    1     0  running  shell
    2     0  blocked  counter
miniOS> hello hi
Hello from a program loaded from disk! I am process 3.
...
[counter pid 2] 5/5
[2 counter finished, exit code 0]

miniOS> spin A &
[2] spin started in background
miniOS> spin B &
[3] spin started in background
miniOS> ABABABABABAB...
```

背景行程的輸出會和 shell 的提示字元交錯出現，這是正常的：大家共用同一個螢幕。

## 動手試試

1. 把 `TIMER_HZ` 改成 10（時間片 100 ms），再跑兩個 `spin`，觀察交錯的變化。
2. 把 idt.c 中呼叫 `schedule()` 的那一行拿掉，再執行 `spin A &`，看看 shell 會怎樣（變成「合作式多工」：行程不主動讓出，別人就沒機會）。
3. 為 `ps` 加上每個行程累計使用的 tick 數（在計時器中斷時對 `current` 加一）。
4. 實作「優先權」：讓 shell 每次被喚醒時優先執行，改善輸入的反應速度。
5. 延伸：每個行程有自己的核心堆疊，讓行程可以在核心裡睡著，取代「重新執行系統呼叫」的技巧。
