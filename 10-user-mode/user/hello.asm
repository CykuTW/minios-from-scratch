; =============================================================================
; hello.asm —— 第一個使用者程式（在 ring 3 執行）
; -----------------------------------------------------------------------------
; 以純二進位格式組譯，載入到使用者空間 0x40000000 執行。
; 它只能透過 int 0x80 系統呼叫請核心幫忙輸出。
; 最後故意讀取核心記憶體，示範「使用者程式無法存取核心」的保護機制。
; =============================================================================

[bits 64]
[org 0x40000000]                ; 與 kernel/user.h 的 USER_BASE 一致

SYS_EXIT  equ 0
SYS_WRITE equ 1

_start:
    ; write(msg1, len1)
    mov rax, SYS_WRITE
    lea rdi, [rel msg1]
    mov rsi, msg1_len
    int 0x80

    ; 讀取目前的 CS，低 2 位元就是目前的特權等級（CPL）
    mov rax, cs
    and rax, 3
    add al, '0'
    mov [rel cpl_digit], al

    mov rax, SYS_WRITE
    lea rdi, [rel msg2]
    mov rsi, msg2_len
    int 0x80

    ; 系統呼叫也會檢查指標：要求核心印出核心記憶體的內容 → 被拒絕，回傳 -1
    mov rax, SYS_WRITE
    mov rdi, 0x10000
    mov rsi, 16
    int 0x80
    cmp rax, -1
    jne .skip
    mov rax, SYS_WRITE
    lea rdi, [rel msg3]
    mov rsi, msg3_len
    int 0x80
.skip:

    mov rax, SYS_WRITE
    lea rdi, [rel msg4]
    mov rsi, msg4_len
    int 0x80

    ; 直接讀取核心記憶體（核心在 0x10000，頁面沒有 USER 位元）→ 分頁錯誤
    ; （abs：明確表示這是絕對位址，不是相對於 RIP 的位址）
    mov rax, [abs 0x10000]

    ; 不會執行到這裡
    mov rax, SYS_EXIT
    mov rdi, 0
    int 0x80

msg1: db "Hello from user mode (ring 3)!", 10
msg1_len equ $ - msg1
msg2: db "My current privilege level (CS & 3) is: "
cpl_digit: db "?", 10
msg2_len equ $ - msg2
msg3: db "sys_write(kernel address) was rejected by the kernel (returned -1).", 10
msg3_len equ $ - msg3
msg4: db "Now trying to read kernel memory at 0x10000 directly...", 10
msg4_len equ $ - msg4
