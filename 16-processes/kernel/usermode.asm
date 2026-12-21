; =============================================================================
; usermode.asm —— 從 ring 0 進入 ring 3
; -----------------------------------------------------------------------------
; CPU 沒有「切換到 ring 3」的專用指令。常見做法是利用 iretq：
; iretq 會從堆疊依序彈出 RIP、CS、RFLAGS、RSP、SS。如果彈出的 CS 是 ring 3 的段，
; CPU 就會降到 ring 3 執行。
;
; 第 16 章：每個行程的 PCB 裡都存著一份 struct interrupt_frame（與中斷發生時
; 堆疊上的格式完全相同）。要讓行程開始（或繼續）執行，只要把 RSP 指向那份 frame，
; 然後走一遍 isr_common 的「後半段」：還原一般暫存器 → 丟掉向量與錯誤碼 → iretq。
;
; void enter_user_frame(struct interrupt_frame *frame);   RDI = frame（不會返回）
; =============================================================================

[bits 64]
section .text
global enter_user_frame

enter_user_frame:
    mov rsp, rdi                ; 把 frame 當成堆疊

    pop r15                     ; 與 isr.asm 的 isr_common 後半段相同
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

    add rsp, 16                 ; 跳過 vector 與 error_code
    iretq                       ; 彈出 RIP、CS、RFLAGS、RSP、SS → 進入 ring 3
