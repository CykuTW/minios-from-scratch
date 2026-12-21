; =============================================================================
; 第 4 章：第二階段載入器 —— 進入 64 位元長模式（Long Mode）
; -----------------------------------------------------------------------------
; x86-64 的 64 位元模式稱為「長模式」。它「規定必須開啟分頁（paging）」，
; 所以進入長模式前要先準備好分頁表。
;
; 路徑：真實模式 → 保護模式（第 3 章）→ 長模式（本章）
;
; 從保護模式進入長模式的步驟：
;   1. 建立分頁表（4 層：PML4 → PDPT → PD → (PT)）
;   2. CR4.PAE = 1（長模式使用 PAE 格式的 64 位元分頁表項）
;   3. CR3 = PML4 的實體位址
;   4. EFER.LME = 1（EFER 是 MSR 0xC0000080，LME = Long Mode Enable）
;   5. CR0.PG = 1（開啟分頁，此時 CPU 進入「相容模式」）
;   6. 遠跳躍到 GDT 中「L 位元 = 1」的 64 位元程式碼段 → 真正進入 64 位元模式
;
; 分頁表放置位置（每張表 4 KB，512 個 8-byte 表項）：
;   0x1000 : PML4
;   0x2000 : PDPT
;   0x3000 : PD
; 我們用 2 MB 的大分頁（PD 表項設 PS 位元），不需要最底層的 PT。
; 一張 PD 有 512 項 × 2 MB = 1 GB，對實體記憶體前 1 GB 做「恆等映射
; （identity mapping）」：虛擬位址 = 實體位址。
; =============================================================================

[bits 16]
[org 0x8000]

CODE32_SEG equ gdt_code32 - gdt_start   ; 0x08
DATA_SEG   equ gdt_data   - gdt_start   ; 0x10
CODE64_SEG equ gdt_code64 - gdt_start   ; 0x18

PML4_ADDR  equ 0x1000
PDPT_ADDR  equ 0x2000
PD_ADDR    equ 0x3000

loader_start:
    mov si, msg_loader
    call print_string

    ; ---------------- 真實模式 → 保護模式（同第 3 章）----------------------
    cli
    in al, 0x92                 ; Fast A20
    or al, 2
    and al, 0xFE
    out 0x92, al
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1                   ; CR0.PE
    mov cr0, eax
    jmp CODE32_SEG:protected_mode_entry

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
; GDT：在第 3 章的基礎上，多一個 64 位元程式碼段
; =============================================================================
align 8
gdt_start:
    dq 0                        ; 0x00：空描述子
gdt_code32:                     ; 0x08：32 位元程式碼段（保護模式用）
    dw 0xFFFF, 0x0000
    db 0x00, 0x9A, 0xCF, 0x00
gdt_data:                       ; 0x10：資料段（保護模式、長模式共用）
    dw 0xFFFF, 0x0000
    db 0x00, 0x92, 0xCF, 0x00
gdt_code64:                     ; 0x18：64 位元程式碼段
    dw 0x0000, 0x0000           ; 長模式中 base/limit 被忽略
    db 0x00, 0x9A
    db 0x20                     ; flags = 0010：L = 1（64 位元），D 必須為 0
    db 0x00
gdt_end:

gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

; =============================================================================
; 32 位元保護模式：建立分頁表並進入長模式
; =============================================================================
[bits 32]
protected_mode_entry:
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000

    ; --- 1. 建立分頁表 -------------------------------------------------------
    ; 先把三張表（0x1000 ~ 0x3FFF，共 12 KB）清成 0
    mov edi, PML4_ADDR
    xor eax, eax
    mov ecx, 3 * 4096 / 4       ; 以 4 bytes 為單位
    rep stosd

    ; 表項的低 12 位元是旗標：bit0 P(存在) bit1 R/W(可寫) bit7 PS(大分頁)
    ; PML4[0] → PDPT
    mov dword [PML4_ADDR], PDPT_ADDR | 0x3      ; P | R/W
    ; PDPT[0] → PD
    mov dword [PDPT_ADDR], PD_ADDR | 0x3        ; P | R/W
    ; PD[i] = i * 2MB | P | R/W | PS，i = 0..511
    mov edi, PD_ADDR
    mov eax, 0x83               ; 第 0 項：實體位址 0，旗標 P|R/W|PS
    mov ecx, 512
.fill_pd:
    mov [edi], eax              ; 表項低 32 位元（高 32 位元已是 0）
    add eax, 0x200000           ; 下一個 2 MB
    add edi, 8                  ; 下一個表項
    loop .fill_pd

    ; --- 2. CR4.PAE = 1 ----------------------------------------------------
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax

    ; --- 3. CR3 = PML4 位址 -------------------------------------------------
    mov eax, PML4_ADDR
    mov cr3, eax

    ; --- 4. EFER.LME = 1 ---------------------------------------------------
    mov ecx, 0xC0000080         ; EFER 的 MSR 編號
    rdmsr                       ; 讀到 EDX:EAX
    or eax, 1 << 8              ; LME
    wrmsr

    ; --- 5. CR0.PG = 1（開啟分頁）--------------------------------------------
    mov eax, cr0
    or eax, 1 << 31
    mov cr0, eax

    ; --- 6. 遠跳躍到 64 位元程式碼段 -----------------------------------------
    jmp CODE64_SEG:long_mode_entry

; =============================================================================
; 64 位元長模式
; =============================================================================
[bits 64]
long_mode_entry:
    ; 長模式中 DS/ES/SS 等的 base/limit 都被忽略，但仍需填入合法的選擇子
    mov ax, DATA_SEG
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov rsp, 0x90000

    mov rsi, msg_lm
    mov rdi, 0xB8000 + 10 * 160
    call print_string_64

.hang:
    hlt
    jmp .hang

; print_string_64：與 32 位元版本相同，只是改用 64 位元暫存器
print_string_64:
    mov ah, 0x0B                ; 顏色：黑底亮青色字
.loop:
    lodsb
    test al, al
    jz .done
    mov [rdi], ax
    add rdi, 2
    jmp .loop
.done:
    ret

msg_loader: db "[loader] Switching to protected mode, then to long mode...", 13, 10, 0
msg_lm:     db "[loader] Now in 64-bit long mode! Paging is on (identity mapped 1 GB).", 0

times 2048 - ($ - $$) db 0
