# 第 15 章：執行磁碟上的程式

## 本章目標

到目前為止，唯一的使用者程式（shell）是嵌入在核心映像檔裡的。本章讓 shell 可以**執行檔案系統中的程式**：輸入程式名稱，核心就從 miniFS 讀出程式、載入記憶體、切到 ring 3 執行，程式結束後再回到 shell。新增程式只要在 `user/programs/` 放一個 `.c` 檔，不用修改核心。

## 功能

- 第 14 章的全部功能
- **新增**：可執行檔格式：16 bytes 標頭，魔術數字 `MXE1`
- **新增**：`exec(name, args)` 系統呼叫：載入程式、傳入命令列參數、等待程式結束後回傳結束碼
- **新增**：程式結束或當掉時，核心恢復 shell 的狀態，讓 shell 繼續執行
- **新增**：使用者程式的建置流程：`user/programs/*.c` 自動編譯並放進檔案系統
- **新增**：三個範例程式：`hello`、`wc`、`fault`
- **新增**：Shell 遇到非內建命令就嘗試執行同名程式；`ls` 標示出 `[program]`

## 與第 14 章的差異

| 檔案 | 變化 |
|------|------|
| `kernel/user.c` / `user.h` | 新增程式區配置、`user_exec()`；`user_exit()` 能回到 shell |
| `kernel/usermode.asm` | `enter_user_mode()` 多一個參數，放到使用者的 RDI |
| `kernel/syscall.c` / `syscall.h` | 新增 `SYS_EXEC`（12）；指標檢查加入程式區；字串複製共用 `copy_string_from_user()` |
| `kernel/idt.c` | `user_exit()` 多傳入中斷框架 |
| `kernel/string.c` / `string.h` | 新增 `memcmp()` |
| `user/crt0.asm` | 加上可執行檔標頭；把 RDI 原封不動傳給 `main` |
| `user/programs/` | 新增：程式的連結腳本與 `hello.c`、`wc.c`、`fault.c` |
| `user/ulib.c` / `ulib.h` | 新增 `exec()`、`strncmp()`、`EXEC_ERR_*` |
| `user/shell.c` | 執行外部程式；`main(const char *args)`；`ls` 標示程式 |
| `Makefile` | shell 與程式共用 `crt0` + `ulib`；程式編譯後放進 `fs.img` |

## 原理說明

### 記憶體配置

shell 和程式同時存在記憶體中，各有自己的區域：

| 虛擬位址 | 內容 |
|----------|------|
| `0x40000000` ~ `0x4000FFFF` | shell 的程式碼與資料 |
| `0x401FC000` ~ `0x401FFFFF` | shell 的堆疊 |
| `0x40400000` ~ `0x4040FFFF` | **程式**的程式碼與資料（本章新增） |
| `0x405FC000` ~ `0x405FFFFF` | **程式**的堆疊，最頂端 128 bytes 放命令列參數（本章新增） |

shell 連結到 `0x40000000`（`user/linker.ld`），程式連結到 `0x40400000`（`user/programs/linker.ld`）。

### 可執行檔格式

檔案系統裡有文字檔也有程式，核心要能分辨。我們用最簡單的方式：每個程式開頭都是 16 bytes 的標頭。

```
offset 0   "MXE1"     魔術數字
offset 4   0 × 12     保留
offset 16  _start     程式進入點
```

標頭寫在 `user/crt0.asm` 最前面，所以每個程式自動都有。核心載入後檢查前 4 bytes，不是 `MXE1` 就拒絕執行。執行 `readme.txt` 會得到 `not an executable file`。

> Linux 用的是 ELF 格式：標頭記錄了各區段要載入到哪裡、進入點在哪。原理一樣，只是資訊多很多。

### exec 的流程

```
shell（ring 3）                         核心（ring 0）
exec("wc", "readme.txt")
  int 0x80 ───────────────────────────> sys_exec()
                                         ├─ 把檔名、參數複製到核心
                                         └─ user_exec()
                                              ├─ fs_find("wc")、檢查大小
                                              ├─ 清空程式區，fs_read 整個檔案到 0x40400000
                                              ├─ 檢查魔術數字 "MXE1"
                                              ├─ 參數字串複製到程式堆疊頂端
                                              ├─ saved_shell_frame = *frame   ← 保存 shell 的所有暫存器
                                              └─ enter_user_mode(0x40400010, 堆疊, 參數位址)
                                                          │ iretq
wc 的 _start → main(args) ... return 0  <─────────────────┘
  crt0：exit(0)，int 0x80 ────────────> user_exit(frame, 0)
                                         ├─ *frame = saved_shell_frame  ← 換回 shell 的暫存器
                                         └─ frame->rax = 0（結束碼）
  <──────────────────────────── iretq ──
exec 回傳 0，shell 繼續
```

關鍵在中斷框架（`struct interrupt_frame`）：它就是「被中斷的程式的全部狀態」。shell 呼叫 `exec` 時，核心把這份框架存起來。程式結束時，再把它放回堆疊上的框架，`iretq` 就會回到 shell 的 `int 0x80` 之後，好像 `exec` 只是一個比較慢的系統呼叫。

程式當掉（例如 `fault` 寫入核心記憶體）時，例外處理也呼叫 `user_exit(frame, -1)`，走同一條路回到 shell。

### 為什麼先把檔名和參數複製到核心

shell 傳來的字串在 shell 的記憶體裡。載入程式時並不會清掉 shell 的記憶體，但先複製到核心有兩個好處：只檢查一次指標，而且之後就不必擔心使用者記憶體被改動。這是處理使用者指標的好習慣。

### 命令列參數

```
程式堆疊：
0x40600000 ┐
           │ "readme.txt\0"     ← 參數字串（最多 128 bytes）
0x405FFF80 ┤ ← RSP 從這裡開始往下長；RDI 也指向這裡
           │ ...
```

`enter_user_mode()` 把參數位址放進 RDI。`crt0` 的 `_start` 不動 RDI 就 `call main`，依照 System V ABI，RDI 就是 `main` 的第一個參數 `const char *args`。

### 限制（刻意保持簡單）

| 限制 | 真實作業系統的做法 |
|------|--------------------|
| 同一時間只有一個程式（程式不能再 exec） | 行程（process）與排程器，多個程式輪流執行 |
| 所有程式共用一份分頁表，程式可以讀寫 shell 的記憶體 | 每個行程有自己的分頁表（自己的 CR3），彼此看不到 |
| 程式固定載入到 `0x40400000`，最大 64 KB | ELF 標頭描述各區段，依需要配置記憶體 |
| 每個程式都靜態連結一份 ulib | 動態連結的共享函式庫 |

## 程式碼導讀

建議閱讀順序：`user/crt0.asm` → `user/programs/hello.c` → `user/shell.c` 的 `execute()` → `kernel/syscall.c` 的 `sys_exec()` → `kernel/user.c` 的 `user_exec()`、`user_exit()`。

## 建置與執行

```sh
make run
```

建置時可以看到程式被放進檔案系統：

```
mkfs: fault                     2907 bytes at sector 4
mkfs: hello                     2997 bytes at sector 10
mkfs: wc                        3090 bytes at sector 16
```

### 預期畫面

```
miniOS> ls
  hello.txt               20 bytes
  layout.txt              210 bytes
  readme.txt              453 bytes
  fault                   2907 bytes  [program]
  hello                   2997 bytes  [program]
  wc                      3090 bytes  [program]
6 files, 9677 bytes
miniOS> hello foo bar
Hello from a program loaded from disk!
  main() is at 0x40400960 (the shell lives at 0x40000000)
  arguments: "foo bar"
miniOS> wc readme.txt
13 lines, 73 words, 453 bytes  readme.txt
miniOS> fault
fault: writing to kernel memory at 0x10000...

[kernel] User program caused exception 14 (Page Fault) at RIP=40400973
[kernel] Page fault address: 10000, error code: 7
[fault exited with code -1]
miniOS> readme.txt
readme.txt: not an executable file
```

## 動手試試

1. 在 `user/programs/` 新增 `upper.c`：讀一個檔案，轉成大寫後用 `file_write` 寫成另一個檔案。`make run` 後直接執行，不用改核心。
2. 在程式中寫入 `0x40000000`（shell 的記憶體），看看會發生什麼事。這正是「每個行程要有自己的分頁表」的原因。
3. 讓核心開機時從檔案系統載入 `shell`，取代 `incbin`（提示：把 shell 也放進 `fs.img`，`kmain` 中用 `fs_find` + `fs_read`）。
4. 延伸方向：
   - **多工**：每個程式一份 `interrupt_frame`，在計時器中斷時切換。這就是行程排程的起點。
   - **獨立位址空間**：每個程式建立自己的 PML4，核心的部分共用，切換程式時載入不同的 CR3。
