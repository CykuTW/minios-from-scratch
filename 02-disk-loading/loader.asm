; =============================================================================
; 第 2 章：第二階段載入器（Loader）
; -----------------------------------------------------------------------------
; 由 boot.asm 載入到 0x8000 後執行。
; 這一章的 loader 只證明「我們成功從磁碟讀到更多程式碼」：印一行字後停機。
; 之後的章節會在這裡切換到保護模式、長模式，並跳進 C 語言核心。
; =============================================================================

[bits 16]
[org 0x8000]

loader_start:
    mov si, msg_loader
    call print_string

.hang:
    hlt
    jmp .hang

; print_string：同 boot.asm（loader 是獨立的二進位檔，所以要自己帶一份）
print_string:
    push ax
    push bx
    mov ah, 0x0E
    xor bh, bh
.loop:
    lodsb
    test al, al
    jz .done
    int 0x10
    jmp .loop
.done:
    pop bx
    pop ax
    ret

msg_loader: db "[loader] Hello from stage 2 loader at 0x8000!", 13, 10, 0

; loader 固定佔 4 個磁區（2 KB），boot.asm 就是照這個大小去讀的
times 2048 - ($ - $$) db 0
