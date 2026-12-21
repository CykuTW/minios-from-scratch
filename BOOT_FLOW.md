# miniOS 開機與執行流程圖

本文件用文字流程圖，從按下電源一路追到 Shell 執行命令，說明 miniOS 的程式碼執行順序。

- 以最完整的**第 17 章**（`17-multitasking/`）為準，檔案路徑都相對於該資料夾。
- 每個步驟後面的 `[Ch N]` 表示「第 N 章加入的」。讀第 N 章時，只看標記 ≤ N 的步驟即可（也可參考最後的「各章執行到哪裡」）。
- 流程圖中的名稱就是原始碼中的標籤或函式名稱，可以直接搜尋，例如 `grep -n detect_memory boot/loader.asm`。

## 目錄

1. [總覽](#1-總覽)
2. [階段一：BIOS 與 MBR（boot/boot.asm）](#2-階段一bios-與-mbrbootbootasm)
3. [階段二：Loader（boot/loader.asm）](#3-階段二loaderbootloaderasm)
4. [階段三：核心初始化（kernel/）](#4-階段三核心初始化kernel)
5. [階段四：第一個行程與 Shell（kernel/process.c、user/）](#5-階段四第一個行程與-shellkernelprocesscuser)
6. [執行期流程：中斷、系統呼叫與例外](#6-執行期流程中斷系統呼叫與例外)
7. [CPU 模式、位址與堆疊對照表](#7-cpu-模式位址與堆疊對照表)
8. [各章執行到哪裡](#8-各章執行到哪裡)

---

## 1. 總覽

```
   電源開啟
      │
      ▼
 ┌──────────┐  16 位元真實模式
 │   BIOS   │  POST 自我檢測，讀 LBA 0 到 0x7C00
 └────┬─────┘
      │ jmp 0x7C00
      ▼
 ┌──────────┐  16 位元真實模式                      boot/boot.asm      [Ch1-2,5]
 │   MBR    │  int 0x13 讀 loader → 0x8000、kernel → 0x10000
 └────┬─────┘
      │ jmp 0x0000:0x8000
      ▼
 ┌──────────┐  16 → 32 → 64 位元                    boot/loader.asm    [Ch2-4,9]
 │  Loader  │  E820 → GDT → 保護模式 → 分頁 → 長模式
 └────┬─────┘
      │ jmp 0x10000
      ▼
 ┌──────────┐  64 位元，ring 0                      kernel/            [Ch5-17]
 │  Kernel  │  _start → kmain → 初始化各子系統
 └────┬─────┘
      │ iretq（降到 ring 3）
      ▼
 ┌──────────┐  64 位元，ring 3，每個行程自己的 CR3   user/              [Ch10-17]
 │ 行程們   │  shell（pid 1）、hello、wc、counter、spin……
 └──────────┘  輪流使用 CPU
      ▲   │
      │   │ int 0x80（系統呼叫）／計時器與鍵盤中斷／例外
      │   ▼
 ┌──────────┐  64 位元，ring 0
 │  Kernel  │  interrupt_handler → 處理
 └──────────┘  → schedule()：可能換成另一個行程（換 CR3 + 換暫存器）→ iretq
```

---

## 2. 階段一：BIOS 與 MBR（`boot/boot.asm`）

```
BIOS
 │  POST（硬體自我檢測）
 │  讀取開機磁碟 LBA 0（512 bytes）到 0x7C00
 │  檢查最後兩個 byte 是否為 0x55 0xAA ── 否 ──> 嘗試下一個開機裝置
 │  DL = 開機磁碟編號（0x80）
 ▼
start:                                                             [Ch1]
 │  cli
 │  DS = ES = SS = 0，SP = 0x7C00（堆疊往下長）
 │  sti
 │  [boot_drive] = DL                                              [Ch2]
 │  print_string("[boot] Loading loader and kernel...")
 │     └─ 逐字呼叫 int 0x10, AH=0x0E
 │
 ├─> read_sectors(LBA 1, 4 個磁區, 段 0x0800)  → loader 到 0x8000  [Ch2]
 │      │  填寫 DAP（磁區數、目的地、LBA）
 │      │  int 0x13, AH=0x42
 │      └─ CF = 1？── 是 ──> print "Disk read error!" → hlt 迴圈
 │
 ├─> read_sectors(LBA 5, 96 個磁區, 段 0x1000) → kernel 到 0x10000 [Ch5]
 │
 │  DL = [boot_drive]
 ▼
jmp 0x0000:0x8000 ──────────────────────────> loader_start
```

---

## 3. 階段二：Loader（`boot/loader.asm`）

### 3.1 真實模式部分（還能用 BIOS）

```
loader_start:                                                     [Ch2]
 │  print_string("[loader] Entering long mode ...")
 │
 ├─> detect_memory                                                [Ch9]
 │      │  ES:DI = 0x5008，EBX = 0，BP = 0
 │      │
 │      │  ┌───────────────────────────────────────────────┐
 │      └─>│ EAX = 0xE820, EDX = 'SMAP', ECX = 24          │
 │         │ int 0x15                                      │
 │         │ CF = 1 或 EAX != 'SMAP' ？ ── 是 ──> 結束     │
 │         │ BP++，DI += 24                                │
 │         │ BP >= 32 或 EBX == 0 ？    ── 是 ──> 結束     │
 │         └────────── 否：再呼叫一次 ─────────────────────┘
 │         [0x5000] = BP（表項數量）
 │
 │  cli                                                           [Ch3]
 │  開啟 A20：port 0x92 |= 0x02
 │  lgdt [gdt_descriptor]         GDT：0x08 code32 / 0x10 data / 0x18 code64
 │  CR0 |= 1（PE）
 ▼
jmp 0x08:protected_mode_entry ─────── 遠跳躍：載入 CS，清掉 16 位元的指令管線
```

### 3.2 32 位元保護模式部分

```
protected_mode_entry:                                             [Ch3]
 │  DS = ES = FS = GS = SS = 0x10
 │  ESP = 0x90000
 │
 │  建立分頁表                                                     [Ch4]
 │   ├─ rep stosd：清空 0x1000 ~ 0x3FFF
 │   ├─ PML4[0] (0x1000) = 0x2000 | P | RW
 │   ├─ PDPT[0] (0x2000) = 0x3000 | P | RW
 │   └─ .fill_pd：PD[i] (0x3000) = i × 2MB | P | RW | PS，i = 0 ~ 511
 │                  → 恆等映射前 1 GB
 │
 │  CR4 |= PAE（bit 5）
 │  CR3  = 0x1000
 │  EFER |= LME（MSR 0xC0000080, bit 8）── rdmsr / wrmsr
 │  CR0 |= PG（bit 31）           → 此時進入「相容模式」
 ▼
jmp 0x18:long_mode_entry ──────────── 跳到 L = 1 的程式碼段 → 真正的 64 位元模式
```

### 3.3 64 位元長模式部分

```
long_mode_entry:                                                  [Ch4]
 │  DS = ES = FS = GS = SS = 0x10
 │  RSP = 0x90000（暫用堆疊）
 ▼
jmp 0x10000 ─────────────────────────────────> kernel 的 _start   [Ch5]
```

---

## 4. 階段三：核心初始化（`kernel/`）

### 4.1 核心進入點（`kernel/entry.asm`）

```
_start:（位於 0x10000，由 linker.ld 放在最前面）                  [Ch5]
 │  清除 .bss：rep stosb，從 __bss_start 到 __bss_end
 │  RSP = stack_top（核心自己的 16 KB 堆疊，在 .bss 中）
 │
 ├─> call kmain ──────────────────────────────> 見 4.2
 │
 ▼  （kmain 不會返回）
.hang: cli; hlt
```

### 4.2 `kmain()`（`kernel/main.c`）

```
kmain()
 │
 ├─ vga_clear() / kprintf(標題)                     vga.c、kprintf.c   [Ch5]
 │
 ├─ gdt_init()                                       gdt.c             [Ch10]
 │    ├─ 建立新 GDT：0x08 核心碼 / 0x10 核心資料 / 0x1B 使用者資料
 │    │              0x23 使用者碼 / 0x28 TSS
 │    ├─ TSS.rsp0 = kernel_stack 頂端（ring 3 → ring 0 時使用）
 │    ├─ lgdt → push CS + lretq 重新載入 CS → 重新載入資料段
 │    └─ ltr 0x28
 │
 ├─ idt_init()                                       idt.c             [Ch6]
 │    ├─ 向量 0 ~ 31  → isr0 ~ isr31（CPU 例外）       0x8E  [Ch6]
 │    ├─ 向量 32 ~ 47 → isr32 ~ isr47（IRQ 0 ~ 15）    0x8E  [Ch7]
 │    ├─ 向量 128     → isr128（系統呼叫）             0xEE  [Ch10]
 │    └─ lidt
 │
 ├─ pic_init()                                       pic.c             [Ch7]
 │    ├─ ICW1 ~ ICW4：IRQ 0 ~ 7 → 向量 32 ~ 39，IRQ 8 ~ 15 → 40 ~ 47
 │    └─ 遮罩：全部關閉，只留 IRQ 2（串接從 PIC）
 │
 ├─ timer_init()                                     timer.c           [Ch7]
 │    ├─ PIT：命令 0x36，除數 11931 → 100 Hz
 │    ├─ irq_register(0, timer_handler)
 │    └─ pic_unmask(0)
 │
 ├─ keyboard_init()                                  keyboard.c        [Ch8]
 │    ├─ irq_register(1, keyboard_handler)
 │    └─ pic_unmask(1)
 │
 ├─ pmm_init()                                       pmm.c             [Ch9]
 │    ├─ bitmap 全部設為「已使用」
 │    ├─ 讀 0x5000 的 E820 表，逐項印出
 │    └─ type 1（可用）且位於 1 MB ~ 1 GB 的頁框 → 設為「空閒」
 │
 ├─ sti() ──────── 從這裡開始，計時器與鍵盤中斷會隨時打斷執行      [Ch7]
 │
 ├─ fs_init()                                        fs.c              [Ch13]
 │    ├─ ata_read_sector(128) → directory（目錄磁區快取）
 │    │     └─ 見 6.4 的 ATA 讀取流程                                 [Ch12]
 │    └─ 檢查 magic == "MFS1" → mounted = 1
 │
 └─ process_start_shell() ───────────────────────> 見 5.1        [Ch16-17]
      （不會返回。第 10 ~ 15 章是 user_run(嵌入核心的 shell)）
```

---

## 5. 階段四：第一個行程與 Shell（`kernel/process.c`、`user/`）

### 5.1 建立第一個行程並進入 ring 3

```
process_start_shell()                                     process.c [Ch16-17]
 │
 ├─> process_spawn("shell", "", SPAWN_DETACHED) ──> 建立行程，見 6.6
 │      結果：shell 的位址空間已建好，PCB.frame 填好，狀態 READY
 │
 │  shell_pid = 1，current = shell，state = RUNNING
 │  write_cr3(shell->pml4)                       換到 shell 的位址空間 [Ch16]
 │
 └─> enter_user_frame(&shell->frame)                   usermode.asm [Ch16]
       │  RSP = &frame                  把 PCB 中的 frame 當成堆疊
       │  pop r15 … rax                 與 isr_common 後半段相同（RDI = 參數位址）
       │  add rsp, 16                   跳過 vector、error_code
       ▼
     iretq   彈出 RIP = 0x40000010、CS = 0x23、RFLAGS = 0x202、RSP、SS = 0x1B
             CPU 依 CS 的 RPL = 3 降到 ring 3 ──────> _start（shell）

（第 10 ~ 15 章：user_run() 把嵌入核心的 shell 複製到 0x40000000，
  enter_user_mode() 手工 push 這 5 個值再 iretq，原理相同。）
```

### 5.2 Shell 主迴圈（`user/crt0.asm`、`user/shell.c`）

```
0x40000000：可執行檔標頭 "MXE1" + 12 bytes 保留                   [Ch15]
_start:（0x40000010，crt0.asm）                                   [Ch11]
 │
 ├─> main(args)（shell.c）            RDI 原封不動 = 第一個參數
 │     │  printf("Welcome to miniOS shell (pid %d)! ...")
 │     │
 │     │  ┌──────────────────────────────────────────────────┐
 │     └─>│ puts("miniOS> ")                                 │
 │        │                                                  │
 │        │ read_line(line)                                  │
 │        │   └─ 迴圈：c = getchar()  ── 系統呼叫，見 6.3    │
 │        │        ├─ '\n'      → 結束這一行                 │
 │        │        ├─ '\b'      → len--，putchar('\b')       │
 │        │        └─ 可顯示字元 → 存入 line，回顯           │
 │        │                                                  │
 │        │ execute(line)                                    │
 │        │   ├─ 結尾有 & → 記下「背景執行」並去掉 [Ch17]    │
 │        │   ├─ 切出「命令名稱」與「參數」                  │
 │        │   ├─ 在 commands[] 中用 strcmp 尋找              │
 │        │   │    ├─ 找到 → commands[i].func(args)          │
 │        │   │    └─ 找不到 → 當成磁碟上的程式：            │
 │        │   │         ├─ 背景 → spawn(..., DETACHED)       │
 │        │   │         └─ 前景 → exec = spawn + wait        │
 │        │   │                   見 6.6                     │
 │        └──────────────── 回到開頭 ────────────────────────┘
 │
 │  （main 只有在 exit 時才會離開，實際上 exit 命令直接呼叫系統呼叫）
 ▼
 RDI = main 的回傳值，RAX = SYS_EXIT，int 0x80 ──> 見 6.5
```

---

## 6. 執行期流程：中斷、系統呼叫與例外

Shell 開始執行後，核心只會在以下三種情況被執行：**硬體中斷**、**系統呼叫**、**CPU 例外**。三者走同一條入口。

### 6.1 共同的中斷入口（`kernel/isr.asm`、`kernel/idt.c`）

```
（ring 3 正在執行 Shell）
 │
 │  事件發生：計時器 IRQ 0 / 鍵盤 IRQ 1 / int 0x80 / 例外
 ▼
CPU 自動處理
 │  因為從 ring 3 進入 ring 0：RSP = TSS.rsp0（切換到核心堆疊）     [Ch10]
 │  push SS, RSP, RFLAGS, CS, RIP（部分例外再 push 錯誤碼）
 │  查 IDT[向量] → 跳到 isrN
 ▼
isrN:                                                             [Ch6]
 │  （若 CPU 沒推錯誤碼）push 0
 │  push N（向量號碼）
 ▼
isr_common:
 │  push rax, rbx, ..., r15        → 堆疊 = struct interrupt_frame
 │  RDI = RSP
 ├─> interrupt_handler(frame)                                     idt.c
 │     │
 │     ├─ 32 ≤ vector < 48 ？ ── 硬體中斷 ──> 6.2（可能排程，6.7）[Ch7]
 │     ├─ vector == 128 ？    ── 系統呼叫 ──> 6.3                 [Ch10]
 │     ├─ (frame->cs & 3) == 3 ？── 使用者程式的例外 ──> 6.5     [Ch10]
 │     ├─ vector == 3 ？      ── int3：印訊息後返回               [Ch6]
 │     └─ 其他                ── 核心例外：紅底印出暫存器 → 停機  [Ch6]
 │
 │  pop r15, ..., rax
 │  add rsp, 16（丟掉向量號碼與錯誤碼）
 ▼
iretq ──────────── 回到 frame 中記錄的行程：
                   通常是被中斷的那一個；若 schedule() 換過 frame，就是下一個行程 [Ch17]
```

### 6.2 硬體中斷：計時器與鍵盤

```
interrupt_handler（vector 32 ~ 47）                               [Ch7]
 │  irq = vector - 32
 ├─> irq_handlers[irq](frame)
 │     │
 │     ├─ IRQ 0：timer_handler()                                  [Ch7]
 │     │     └─ ticks++
 │     │
 │     └─ IRQ 1：keyboard_handler()                               [Ch8]
 │           ├─ scancode = inb(0x60)
 │           ├─ Shift 按下／放開？── 更新 shift_pressed，返回
 │           ├─ 放開事件（bit 7 = 1）？── 忽略，返回
 │           ├─ c = shift ? scancode_shift[sc] : scancode_normal[sc]
 │           └─ 放入環形緩衝區 buffer[head]，head++
 │
 ├─> pic_send_eoi(irq)        沒送 EOI，PIC 就不會再送下一個中斷
 │
 └─> irq == 0 且 (frame->cs & 3) == 3（計時器打斷了 ring 3）？         [Ch17]
       ├─ 是 → schedule(frame)：時間片用完，換下一個行程，見 6.7
       └─ 否 → 直接返回（打斷的是核心本身，例如排程器閒置時）
```

### 6.3 系統呼叫：以「按一個鍵」、「cat 檔案」與「寫入檔案」為例

```
Shell（ring 3）                         核心（ring 0）
─────────────────                       ──────────────────────────────────────
getchar()                    ulib.c
 │ RAX = 2 (SYS_GETCHAR)
 │ int 0x80 ──────────────────────────> 6.1 → interrupt_handler
 │                                       └─> syscall_handler(frame)       syscall.c
 │                                             switch (frame->rax)
 │                                             case SYS_GETCHAR:
 │                                               process_wait_keyboard(frame)       [Ch17]
 │                                                ├─ keyboard_read_char() 有字元？
 │                                                │    └─ 是 → frame->rax = 字元，返回
 │                                                └─ 否（緩衝區是空的）：
 │                                                     frame->rip -= 2   ← 倒回 int 0x80
 │                                                     waiting_keyboard = 1
 │                                                     state = BLOCKED
 │                                                     schedule(frame)  → 換別的行程（6.7）
 │
 │   …… 其他行程執行，或 CPU 閒置 ……
 │   按下按鍵 → 鍵盤中斷（6.2）放進緩衝區
 │   schedule() 中 wake_up_processes() 發現有按鍵 → shell 改回 READY
 │   輪到 shell → 從 int 0x80 重新執行 getchar → 這次有字元了
 │ <────────────────────────── iretq ────────
 │ RAX = 字元
 ▼

（第 11 ~ 16 章：keyboard_getchar() 直接在核心裡 sti; hlt 等待，CPU 只能空等。）

cat readme.txt               shell.c
 │ 迴圈：file_read(name, offset, buf, 256)
 │   RAX = 9 (SYS_FILE_READ)
 │   RDI = name, RSI = offset, RDX = buf, R10 = 256
 │   int 0x80 ────────────────────────> syscall_handler
 │                                       └─> sys_file_read()               syscall.c
 │                                             ├─ copy_name_from_user()：逐字檢查位址
 │                                             ├─ user_range_ok(buf, len)
 │                                             ├─ fs_find(name)：在目錄中 strcmp   fs.c
 │                                             └─ fs_read(file, offset, buf, len)
 │                                                  └─ 迴圈每個磁區：
 │                                                     lba = 128 + start + pos / 512
 │                                                     ata_read_sector(lba)   → 6.4
 │                                                     memcpy 需要的部分到 buf
 │                                             frame->rax = 讀到的 bytes 數
 │ <────────────────────────── iretq ────────
 │   n == 0 → 檔尾，結束
 │   n > 0  → write(buf, n)（SYS_WRITE → vga_putc），offset += n，繼續
 ▼

write note.txt hi            shell.c                                       [Ch14]
 │ file_write("note.txt", "hi\n", 3)
 │   RAX = 10 (SYS_FILE_WRITE)，int 0x80 ─> sys_file_write()               syscall.c
 │                                          └─> fs_write(name, buf, len)   fs.c
 │                                                ├─ find_index：有同名檔案嗎？
 │                                                │    └─ 沒有 → 準備新的目錄項（滿了 → -1）
 │                                                ├─ 原位置放得下？
 │                                                │    ├─ 是 → 覆寫原位置
 │                                                │    └─ 否 → 從 next_free_sector 配置
 │                                                ├─ 逐磁區 ata_write_sector()   → 6.4
 │                                                │      ← 先寫資料
 │                                                ├─ 更新目錄項、next_free_sector
 │                                                └─ save_directory()           ← 最後寫目錄
 │ <──────────────────────────── iretq ──── RAX = 寫入的 bytes 數
 ▼
```

### 6.4 ATA 讀寫一個磁區（`kernel/ata.c`）

```
ata_read_sector(lba, buf)                    ata_write_sector(lba, buf)      [Ch12 / Ch14]
 │                                            │
 └─> ata_start_command(lba, 0x20)            └─> ata_start_command(lba, 0x30)
      │  （讀寫共用，第 14 章抽出來）
      ├─ ata_wait_not_busy()：讀 0x1F7 直到 BSY = 0（0xFF 或逾時 → 回傳 -1）
      ├─ outb(0x1F6, 0xE0 | lba[27:24])     選主碟、LBA 模式
      ├─ outb(0x1F2, 1)                     磁區數
      ├─ outb(0x1F3 / 0x1F4 / 0x1F5, lba[7:0] / [15:8] / [23:16])
      ├─ outb(0x1F7, 命令)                  0x20 READ / 0x30 WRITE
      ├─ ata_delay_400ns()：讀 0x3F6 四次
      └─ ata_wait_not_busy()
           └─ ERR / DF = 1，或 DRQ = 0 ？── 是 ──> 回傳 -1
 │                                            │
 ├─ 重複 256 次：                             ├─ 重複 256 次：
 │    buf[i] = inw(0x1F0)                     │    outw(0x1F0, buf[i])
 ▼                                            ├─ outb(0x1F7, 0xE7)   CACHE FLUSH
回傳 0                                        ├─ 等待 BSY = 0，檢查錯誤
                                              ▼
                                             回傳 0
```

### 6.5 行程結束、當掉或被 kill

```
（A）exit(code)              （B）例外（例如寫入 0x10000）   （C）另一個行程 kill(pid)
 │ RAX = 0，int 0x80           │ 分頁錯誤，vector 14            │ RAX = 17，int 0x80
 ▼                             ▼                               ▼
syscall_handler              interrupt_handler               syscall_handler
 │                             │ (cs & 3) == 3 → 印出例外資訊    │
 ▼                             ▼                               ▼
process_exit(frame, code)    process_exit(frame, -1)         process_kill(pid)
 │                             │                               │ 不能 kill 自己
 └──────────────┬──────────────┘                               │
                ▼                                              ▼
terminate(p, code)                                            terminate(p, -9)
 │                                                          process.c [Ch16-17]
 ├─ CR3 正是 p 的位址空間？→ write_cr3(KERNEL_PML4)   不能拆掉腳下正在用的表格
 ├─ paging_destroy_address_space(p->pml4)            頁框、PT、PD、PDPT、PML4 還給 PMM
 ├─ p 的子行程 → 變成孤兒（parent_pid = 0），已是 ZOMBIE 的直接回收
 ├─ 有父行程？
 │    ├─ 是 → state = ZOMBIE，保留 exit_code
 │    │       父行程正在 wait 它？→ 父行程改回 READY（會重新執行 wait）
 │    └─ 否 → state = UNUSED，印出 "[pid name finished, exit code N]"
 └─ p 是登入 shell？→ 再 spawn 一個新的 shell
 │
 ▼
（A）（B）：schedule(frame) ─> 換下一個行程（6.7）；（C）：回到呼叫 kill 的行程
```

### 6.6 建立行程與等待：spawn、wait、exec

```
shell（ring 3）：wc readme.txt（前景）
 │ exec("wc", "readme.txt")                 ulib.c：exec = spawn + wait   [Ch17]
 │
 ├─ spawn("wc", "readme.txt", 0)
 │    RAX = 12，int 0x80 ──────────> sys_spawn                          syscall.c
 │                                    ├─ 複製檔名與參數到核心
 │                                    └─> process_spawn()                process.c
 │                                         ├─ fs_find、檢查 "MXE1"      找不到/不是程式 → 錯誤碼
 │                                         ├─ 行程表找 UNUSED 的一格     滿了 → EXEC_ERR_NO_PROC
 │                                         ├─ paging_create_address_space()            [Ch16]
 │                                         │    新 PML4 + PDPT，PDPT[0] = 核心的 PD（共用）
 │                                         ├─ map_user_pages：0x40000000 16 頁、0x401FC000 4 頁
 │                                         ├─ load_file：paging_get_phys 查實體位址，
 │                                         │    透過恆等映射把檔案寫進「別人的」位址空間
 │                                         ├─ 參數寫到 0x401FFF80
 │                                         ├─ PCB.frame：RIP = 0x40000010、RSP = RDI = 0x401FFF80、
 │                                         │            CS = 0x23、SS = 0x1B、RFLAGS = 0x202
 │                                         └─ state = READY，回傳 pid（不切換行程）
 │ <─────────────────── iretq ─── RAX = pid
 │
 └─ wait(pid)
      RAX = 14，int 0x80 ──────────> process_wait(frame, pid)
                                      ├─ 子行程已是 ZOMBIE → 取走結束碼，PCB → UNUSED，回傳
                                      └─ 還在跑 → waiting_pid = pid
                                                  frame->rip -= 2，BLOCKED，schedule()
                                                  ── wc 輪到 CPU，開始執行 ──
                                                  ……
                                                  wc exit → terminate → shell 改回 READY
                                                  輪到 shell → 重新執行 wait → 子行程是 ZOMBIE
   <─────────────────── iretq ─── RAX = wc 的結束碼

背景執行（wc readme.txt &）：shell 只呼叫 spawn(..., SPAWN_DETACHED)，不 wait。
  新行程沒有父行程，結束時 terminate() 直接回收並印出訊息。
```

### 6.7 排程器：schedule()（`kernel/process.c`）

```
schedule(frame)                                                         [Ch17]
 │  frame = 目前中斷堆疊上的框架，屬於 current
 │
 ├─ 1. 保存目前行程
 │     current 是 RUNNING → current->frame = *frame，state = READY（時間片用完）
 │     current 是 BLOCKED → current->frame = *frame（RIP / RAX 已由呼叫者調整好）
 │     current 已結束     → 不保存
 │
 ├─ 2. 選下一個
 │     ┌───────────────────────────────────────────────────────────┐
 │     │ wake_up_processes()                                       │
 │     │   waiting_keyboard 且 keyboard_has_char() → READY         │
 │     │   wake_tick 且 timer_ticks() ≥ wake_tick  → READY         │
 │     │ pick_next()：從 current 的下一格開始，找第一個 READY      │
 │     │   找到 → 跳出                                             │
 │     │   找不到（全部都在等）→ sti; hlt; cli 閒置，等下一個中斷  │
 │     └──────────────────── 再檢查一次 ───────────────────────────┘
 │
 └─ 3. 切換
       current = next，state = RUNNING
       write_cr3(next->pml4)         換位址空間
       *frame = next->frame          換暫存器
       │
       ▼
     返回 interrupt_handler → isr_common 還原「next 的」暫存器 → iretq 進入 next

時間軸範例：背景同時執行 spin A、spin B，shell 在等按鍵

 tick:     1      2      3      4      5      6
 CPU:   [spin A][spin B][spin A][spin B][shell][spin A] ...
              ▲       ▲       ▲       ▲   ▲
              └ 每次計時器中斷打斷 ring 3 → schedule() 換下一個 READY
                                           └ 使用者按了鍵 → shell 變 READY，輪到它就處理輸入
```

---

## 7. CPU 模式、位址與堆疊對照表

| 階段 | 程式位置 | CPU 模式 | 特權 | 堆疊 | 分頁 | 可用 BIOS |
|------|----------|----------|------|------|------|-----------|
| BIOS | ROM | 16 位元真實模式 | — | BIOS 自訂 | 關 | ✓ |
| MBR `start` | `0x7C00` | 16 位元真實模式 | — | `0x7C00` 往下 | 關 | ✓ |
| `loader_start` | `0x8000` | 16 位元真實模式 | — | `0x7C00` 往下 | 關 | ✓ |
| `protected_mode_entry` | `0x8000` 附近 | 32 位元保護模式 | ring 0 | `0x90000` | 關 → 開 | ✗ |
| `long_mode_entry` | `0x8000` 附近 | 64 位元長模式 | ring 0 | `0x90000` | 開 | ✗ |
| 核心 `_start` / `kmain` | `0x10000` 起 | 64 位元長模式 | ring 0 | `stack_top`（.bss） | 開 | ✗ |
| 每個行程（含 shell，第 16 章起） | `0x40000010` 起，各自的 CR3 | 64 位元長模式 | ring 3 | `0x401FFF80` 往下 | 開 | ✗ |
| 排程器閒置 | 核心 | 64 位元長模式 | ring 0 | `TSS.rsp0`（中斷處理中） | 開 | ✗ |
| 中斷 / 系統呼叫 | 核心 | 64 位元長模式 | ring 0 | `TSS.rsp0`（`kernel_stack`） | 開 | ✗ |

---

## 8. 各章執行到哪裡

| 章 | 流程走到哪裡結束 | 對應本文件 |
|----|------------------|-----------|
| 1  | MBR 印字後 `hlt` | 2（只有 `start` 與 `print_string`） |
| 2  | loader 印字後 `hlt` | 2 → 3.1 開頭 |
| 3  | 保護模式中寫 VGA 後 `hlt` | 3.1 → 3.2（不含分頁） |
| 4  | 長模式中寫 VGA 後 `hlt` | 3.1 → 3.3 |
| 5  | `kmain` 印字後 `hlt` | 2 → 4.1 → 4.2（只有 VGA） |
| 6  | `kmain` 觸發 int3（返回）、除以零（停機） | + 6.1 的例外分支 |
| 7  | 主迴圈 `hlt`，每秒印 uptime | + `pic_init`、`timer_init`、`sti`、6.2 計時器 |
| 8  | 打字機迴圈 | + `keyboard_init`、6.2 鍵盤 |
| 9  | 配置記憶體、對應分頁、觸發分頁錯誤 | + `detect_memory`、`pmm_init`、`paging_map_page` |
| 10 | 使用者程式 `hello.asm` 執行後被終止，停機 | + `gdt_init`、5.1（`user_run` 版本）、6.3（write）、6.5（B，停機不重啟） |
| 11 | Shell 互動 | + 5.2、6.3（getchar，在核心中等待的版本）、6.5 重啟 shell |
| 12 | Shell + `disk` 命令 | + 開機磁碟自我測試、6.4 |
| 13 | Shell + `ls` / `cat` | + `fs_init`、6.3（cat） |
| 14 | Shell + `write` / `rm`，檔案寫回磁碟 | + 6.3（write）、6.4（寫入） |
| 15 | Shell 執行磁碟上的程式（共用一份分頁表，程式在 `0x40400000`） | + 可執行檔標頭與參數；exec 時保存 shell 的 frame，程式結束時放回 |
| 16 | 每個程式是獨立位址空間的行程，單工 | + 5.1、6.5（terminate 的前半）、6.6（建立行程的部分）、exec 直接切換 CR3 |
| 17 | 搶佔式多工，背景執行 | 全部，包括 6.2 的排程、6.3 的阻塞、6.6 的 wait、6.7 |
