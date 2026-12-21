; =============================================================================
; usermode.asm —— 從 ring 0 進入 ring 3
; -----------------------------------------------------------------------------
; CPU 沒有「切換到 ring 3」的專用指令。常見做法是利用 iretq：
; iretq 會從堆疊依序彈出 RIP、CS、RFLAGS、RSP、SS。如果彈出的 CS 是 ring 3 的段，
; CPU 就會降到 ring 3 執行。所以我們只要「手工堆出一個中斷返回用的堆疊」即可。
;
; void enter_user_mode(uint64_t entry, uint64_t user_stack);
;   RDI = 使用者程式進入點，RSI = 使用者堆疊頂端
; =============================================================================

[bits 64]
section .text
global enter_user_mode

USER_DS equ 0x18 | 3            ; 必須與 gdt.h 一致
USER_CS equ 0x20 | 3

enter_user_mode:
    mov ax, USER_DS
    mov ds, ax
    mov es, ax

    push USER_DS                ; SS
    push rsi                    ; RSP
    push 0x202                  ; RFLAGS：bit 9 IF = 1（ring 3 中斷保持開啟），bit 1 恆為 1
    push USER_CS                ; CS
    push rdi                    ; RIP
    iretq
