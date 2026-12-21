; =============================================================================
; isr.asm —— 中斷服務常式（Interrupt Service Routine）的組合語言入口
; -----------------------------------------------------------------------------
; 中斷 / 例外發生時，CPU 會自動做這些事（64 位元模式）：
;   1. 依中斷向量號碼查 IDT，找到處理常式的位址
;   2. 把 SS、RSP、RFLAGS、CS、RIP 推上堆疊（共 5 個 8-byte 值）
;   3. 部分例外（如 #GP、#PF）還會多推一個「錯誤碼（error code）」
;   4. 跳到處理常式
; 處理完用 iretq 指令把上述值彈回去，回到原本被中斷的地方。
;
; CPU 不會幫我們保存一般暫存器（RAX、RBX...），而 C 函式會任意使用它們，
; 所以入口要先全部推上堆疊，回去前再還原。
;
; 為了讓所有中斷都能走同一條路（isr_common），每個向量各有一個小入口：
;   - 推一個假的錯誤碼 0（如果 CPU 沒有推的話），讓堆疊格式一致
;   - 推中斷向量號碼，讓 C 程式知道是哪一個中斷
; 最後堆疊的樣子與 idt.h 的 struct interrupt_frame 完全對應。
; =============================================================================

[bits 64]
section .text

extern interrupt_handler           ; C 語言的總處理函式（idt.c）

; 沒有錯誤碼的例外：自己推一個 0
%macro ISR_NOERR 1
isr%1:
    push 0                          ; 假錯誤碼
    push %1                         ; 中斷向量號碼
    jmp isr_common
%endmacro

; CPU 會自動推錯誤碼的例外
%macro ISR_ERR 1
isr%1:
    push %1                         ; 中斷向量號碼（錯誤碼 CPU 已經推了）
    jmp isr_common
%endmacro

; CPU 例外 0 ~ 31（哪些有錯誤碼是 Intel 手冊規定的）
ISR_NOERR 0     ; #DE 除以零
ISR_NOERR 1     ; #DB 除錯
ISR_NOERR 2     ;     NMI
ISR_NOERR 3     ; #BP 中斷點（int3）
ISR_NOERR 4     ; #OF 溢位
ISR_NOERR 5     ; #BR 超出範圍
ISR_NOERR 6     ; #UD 無效指令
ISR_NOERR 7     ; #NM 無數學協處理器
ISR_ERR   8     ; #DF 雙重錯誤
ISR_NOERR 9     ;     協處理器段溢位（已淘汰）
ISR_ERR   10    ; #TS 無效 TSS
ISR_ERR   11    ; #NP 區段不存在
ISR_ERR   12    ; #SS 堆疊段錯誤
ISR_ERR   13    ; #GP 一般保護錯誤
ISR_ERR   14    ; #PF 分頁錯誤
ISR_NOERR 15    ;     保留
ISR_NOERR 16    ; #MF x87 浮點錯誤
ISR_ERR   17    ; #AC 對齊檢查
ISR_NOERR 18    ; #MC 機器檢查
ISR_NOERR 19    ; #XM SIMD 浮點錯誤
ISR_NOERR 20    ; #VE 虛擬化例外
ISR_ERR   21    ; #CP 控制保護例外
%assign i 22
%rep 10         ; 22 ~ 31 保留
ISR_NOERR i
%assign i i+1
%endrep

; 硬體中斷 IRQ 0 ~ 15，被 PIC 重新對應到向量 32 ~ 47（見 pic.c）
; 硬體中斷沒有錯誤碼
%assign i 32
%rep 16
ISR_NOERR i
%assign i i+1
%endrep

; 系統呼叫：int 0x80（向量 128）
global isr128
ISR_NOERR 128

; -----------------------------------------------------------------------------
; 共同處理流程
; -----------------------------------------------------------------------------
isr_common:
    ; 保存一般暫存器（順序要與 struct interrupt_frame 相反，因為堆疊往下長）
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15

    ; 呼叫 C：interrupt_handler(struct interrupt_frame *frame)
    ; System V ABI：第一個參數放在 RDI。此時 RSP 正好指向我們建立的 frame。
    ; （CPU 進入中斷時會先把 RSP 對齊 16，再推 5+2+15 = 22 個 8-byte 值，
    ;   所以這裡的 RSP 仍是 16 的倍數，符合 ABI 對 call 的要求。）
    mov rdi, rsp
    call interrupt_handler

    ; 還原一般暫存器
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax

    add rsp, 16                     ; 丟掉「向量號碼」和「錯誤碼」
    iretq                           ; 彈回 RIP、CS、RFLAGS、RSP、SS

; -----------------------------------------------------------------------------
; 入口位址表，讓 C 程式可以用迴圈設定 IDT
; -----------------------------------------------------------------------------
section .data
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 48
    dq isr%+i
%assign i i+1
%endrep
