; =============================================================================
; 第 3 章：第二階段載入器 —— 進入 32 位元保護模式（Protected Mode）
; -----------------------------------------------------------------------------
; 真實模式（Real Mode）的限制：
;   - 只能用 16 位元暫存器，定址空間只有 1 MB（segment * 16 + offset）
;   - 沒有任何記憶體保護
; 保護模式（Protected Mode）：
;   - 32 位元暫存器、4 GB 定址空間
;   - 區段（segment）改由「全域描述表 GDT」描述，段暫存器存的是「選擇子（selector）」
;   - 有特權等級（ring 0 ~ 3）
;
; 進入保護模式的步驟：
;   1. 關中斷（cli）—— 此時還沒有保護模式用的中斷表（IDT）
;   2. 開啟 A20 位址線 —— 否則第 20 條位址線永遠是 0，無法存取超過 1 MB 的奇數 MB
;   3. 用 lgdt 載入 GDT
;   4. 把 CR0 的 PE（bit 0）設為 1
;   5. 用一個「遠跳躍」載入新的 CS，並清空 CPU 預先抓取的 16 位元指令
;   6. 設定其他段暫存器（DS、ES、SS...）與堆疊
;
; 注意：進入保護模式後就「不能再呼叫 BIOS」了（BIOS 是 16 位元程式）。
;       要印字只能直接寫入 VGA 文字模式的顯示記憶體 0xB8000。
; =============================================================================

[bits 16]
[org 0x8000]

CODE_SEG equ gdt_code - gdt_start   ; = 0x08，程式碼段選擇子
DATA_SEG equ gdt_data - gdt_start   ; = 0x10，資料段選擇子

loader_start:
    mov si, msg_loader
    call print_string

    ; --- 1. 關閉中斷 --------------------------------------------------------
    cli

    ; --- 2. 開啟 A20（使用「Fast A20」：I/O port 0x92 的 bit 1）-------------
    in al, 0x92
    or al, 2
    and al, 0xFE                ; bit 0 是「系統重置」，千萬不要設到
    out 0x92, al

    ; --- 3. 載入 GDT --------------------------------------------------------
    lgdt [gdt_descriptor]

    ; --- 4. 設定 CR0.PE = 1 -------------------------------------------------
    mov eax, cr0
    or eax, 1
    mov cr0, eax

    ; --- 5. 遠跳躍到 32 位元程式碼，CS 會被設成 CODE_SEG -------------------
    jmp CODE_SEG:protected_mode_entry

; print_string：BIOS Teletype 輸出（只能在真實模式使用）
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

; =============================================================================
; GDT（Global Descriptor Table）
; -----------------------------------------------------------------------------
; 每個描述子（descriptor）8 bytes，描述一個區段的 基底(base)、界限(limit)、權限。
; 我們使用「平坦模型（flat model）」：base = 0、limit = 4 GB，
; 等於不使用分段，邏輯位址 = 線性位址，記憶體保護之後交給分頁（paging）處理。
;
; 描述子格式（由低位元組到高位元組）：
;   limit[0:15], base[0:15], base[16:23], access, flags|limit[16:19], base[24:31]
; access byte：P(存在) DPL(特權2位) S(1=程式/資料) Type(4位)
;   0x9A = 1001 1010 = 存在, ring 0, 程式碼段, 可執行/可讀
;   0x92 = 1001 0010 = 存在, ring 0, 資料段, 可讀寫
; flags（高 4 位）：G(粒度 4KB) D/B(32 位元) L(64 位元) AVL
;   0xC  = 1100 = 粒度 4 KB、32 位元段
; =============================================================================
align 8
gdt_start:
gdt_null:                       ; 第 0 個描述子規定必須是空的
    dq 0
gdt_code:                       ; 選擇子 0x08：32 位元程式碼段
    dw 0xFFFF                   ; limit[0:15]
    dw 0x0000                   ; base[0:15]
    db 0x00                     ; base[16:23]
    db 0x9A                     ; access
    db 0xCF                     ; flags(0xC) | limit[16:19](0xF)
    db 0x00                     ; base[24:31]
gdt_data:                       ; 選擇子 0x10：資料段
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 0x92
    db 0xCF
    db 0x00
gdt_end:

gdt_descriptor:                 ; lgdt 的運算元：GDT 大小 - 1 與 GDT 位址
    dw gdt_end - gdt_start - 1
    dd gdt_start

; =============================================================================
; 32 位元保護模式
; =============================================================================
[bits 32]
protected_mode_entry:
    ; --- 6. 設定資料段與堆疊 -------------------------------------------------
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000            ; 堆疊放在 0x90000（往下長）

    ; 直接寫 VGA 顯示記憶體：印在第 10 列（每列 80 字元 * 2 bytes）
    mov esi, msg_pm
    mov edi, 0xB8000 + 10 * 160
    call print_string_32

.hang:
    hlt
    jmp .hang

; -----------------------------------------------------------------------------
; print_string_32：直接寫入 VGA 文字模式記憶體
;   輸入：ESI = 字串位址，EDI = 螢幕記憶體位址
; VGA 文字模式（80x25）每個字元佔 2 bytes：
;   byte 0 = ASCII 字元，byte 1 = 顏色屬性（高 4 位背景色、低 4 位前景色）
; -----------------------------------------------------------------------------
print_string_32:
    mov ah, 0x0A                ; 顏色：黑底亮綠字
.loop:
    lodsb
    test al, al
    jz .done
    mov [edi], ax               ; 一次寫入「字元 + 顏色」兩個 bytes
    add edi, 2
    jmp .loop
.done:
    ret

msg_loader: db "[loader] Switching to 32-bit protected mode...", 13, 10, 0
msg_pm:     db "[loader] Now in 32-bit protected mode! (written directly to VGA memory)", 0

times 2048 - ($ - $$) db 0
