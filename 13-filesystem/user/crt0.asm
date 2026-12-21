; =============================================================================
; crt0.asm —— 使用者程式的啟動碼（C RunTime 0）
; -----------------------------------------------------------------------------
; 核心跳到 USER_BASE（0x40000000）開始執行，linker.ld 把 _start 放在最前面。
; 它的工作很簡單：呼叫 main()，main 返回後用它的回傳值呼叫 exit。
; （.bss 不用清零：核心載入程式前已經把整個使用者空間清成 0）
; =============================================================================
[bits 64]
section .text.entry
global _start
extern main

SYS_EXIT equ 0

_start:
    call main
    mov rdi, rax                ; exit(main 的回傳值)
    mov rax, SYS_EXIT
    int 0x80
.hang:
    jmp .hang                   ; 不會執行到這裡
