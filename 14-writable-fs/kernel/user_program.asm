; =============================================================================
; user_program.asm —— 把使用者程式的二進位檔「嵌入」核心映像檔
; -----------------------------------------------------------------------------
; 我們還沒有檔案系統，所以直接用 NASM 的 incbin 把 build/user/shell.bin
; 整個塞進核心的 .rodata，核心再把它複製到使用者空間執行。
; =============================================================================
section .rodata
global user_program_start
global user_program_end

user_program_start:
    incbin "build/user/shell.bin"
user_program_end:
