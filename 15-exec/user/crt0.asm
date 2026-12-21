; =============================================================================
; crt0.asm —— 使用者程式的啟動碼（C RunTime 0），shell 與所有程式共用
; -----------------------------------------------------------------------------
; 第 15 章起，每個使用者程式開頭都有一個 16 bytes 的「可執行檔標頭」：
;   offset 0  : 魔術數字 "MXE1"，核心用它判斷這個檔案能不能執行
;   offset 4  : 保留，補到 16 bytes
;   offset 16 : _start（程式進入點）
; linker.ld 把 .text.entry 放在最前面，所以標頭一定位於檔案開頭。
;
; 核心跳到 _start 時，RDI = 命令列參數字串的位址（shell 為 0）。
; _start 不動 RDI 直接呼叫 main，RDI 就成為 main(const char *args) 的參數。
; main 返回後，用它的回傳值呼叫 exit。
; （.bss 不用清零：核心載入程式前已經把整個使用者空間清成 0）
; =============================================================================
[bits 64]
section .text.entry
global _start
extern main

SYS_EXIT equ 0

header:
    db "MXE1"                   ; 魔術數字（必須與 kernel/user.h 的 EXE_MAGIC 一致）
    times 12 db 0               ; 保留

_start:                         ; offset 16
    call main
    mov rdi, rax                ; exit(main 的回傳值)
    mov rax, SYS_EXIT
    int 0x80
.hang:
    jmp .hang                   ; 不會執行到這裡
