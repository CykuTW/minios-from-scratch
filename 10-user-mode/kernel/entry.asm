; =============================================================================
; 核心進入點（kernel entry）
; -----------------------------------------------------------------------------
; loader 在 64 位元模式下跳到 0x10000，也就是這裡的 _start
; （linker.ld 把 .text.entry 區段放在核心最前面）。
;
; C 程式開始執行前，需要先準備兩件事：
;   1. 把 .bss 清成 0：C 語言規定未初始化的全域變數初值為 0，
;      但 .bss 不佔映像檔空間（objcopy 不會輸出它），記憶體裡可能是垃圾。
;   2. 設定堆疊：C 函式呼叫需要堆疊。
; =============================================================================

[bits 64]

section .text.entry
global _start
extern kmain
extern __bss_start, __bss_end      ; 由 linker.ld 定義

_start:
    ; 1. 清除 .bss（此時還在使用 loader 的暫用堆疊 0x90000）
    mov rdi, __bss_start
    mov rcx, __bss_end
    sub rcx, rdi                    ; rcx = .bss 大小
    xor eax, eax
    rep stosb                       ; 重複 rcx 次：[rdi++] = al

    ; 2. 切換到核心自己的堆疊（在 .bss 裡，往低位址長）
    mov rsp, stack_top

    ; 3. 進入 C 語言世界
    call kmain

    ; kmain 不應該返回；萬一返回了就停機
.hang:
    cli
    hlt
    jmp .hang

section .bss
align 16
stack_bottom:
    resb 16384                      ; 16 KB 核心堆疊
stack_top:
