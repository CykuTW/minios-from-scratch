; =============================================================================
; 第 4 章：開機磁區（與第 2 章相同） —— 從磁碟載入第二階段載入器（Loader）
; -----------------------------------------------------------------------------
; 512 bytes 太小，放不下「切換到保護模式 / 長模式」等後續程式。
; 常見做法是把開機分成兩階段：
;   Stage 1（本檔，MBR）：只負責把 Stage 2 從磁碟讀進記憶體，然後跳過去。
;   Stage 2（loader.asm）：空間比較大，可以做更多準備工作。
;
; 磁碟映像檔配置（1 個磁區 = 512 bytes，LBA = 從 0 開始的磁區編號）：
;   LBA 0      : boot.bin   (本檔，512 bytes)
;   LBA 1 ~ 4  : loader.bin (2 KB)
;
; 記憶體配置：
;   0x7C00 : 本檔（BIOS 載入）
;   0x8000 : loader（由本檔載入）
; =============================================================================

[bits 16]
[org 0x7C00]

LOADER_SEG      equ 0x0800      ; loader 載入到 0x0800:0000 = 實體位址 0x8000
LOADER_LBA      equ 1           ; loader 從第 1 號磁區開始
LOADER_SECTORS  equ 4           ; loader 佔 4 個磁區（2 KB）

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    ; BIOS 跳過來時，DL = 開機磁碟的編號（第一顆硬碟是 0x80）。
    ; 之後讀磁碟要用到，先存起來。
    mov [boot_drive], dl

    mov si, msg_boot
    call print_string

    ; --- 載入 loader --------------------------------------------------------
    mov eax, LOADER_LBA         ; 起始磁區
    mov cx, LOADER_SECTORS      ; 磁區數
    mov dx, LOADER_SEG          ; 目的地段落位址（offset 固定 0）
    call read_sectors

    ; --- 跳到 loader --------------------------------------------------------
    mov dl, [boot_drive]        ; 把開機磁碟編號傳給 loader
    jmp 0x0000:0x8000           ; 遠跳躍（far jump）：CS = 0, IP = 0x8000

; -----------------------------------------------------------------------------
; read_sectors：用 BIOS int 0x13, AH=0x42（LBA 擴充讀取）讀取磁區
;   輸入：EAX = 起始 LBA，CX = 磁區數（<= 127），DX = 目的段落（offset 為 0）
;   失敗時印出錯誤並停機
;
; AH=0x42 需要一個記憶體中的「磁碟位址封包（DAP, Disk Address Packet）」：
;   offset 0 : 封包大小 (0x10)
;   offset 1 : 保留 (0)
;   offset 2 : 要讀的磁區數
;   offset 4 : 目的地 offset
;   offset 6 : 目的地 segment
;   offset 8 : 起始 LBA（64 位元）
; 相較於舊式的 CHS（磁柱/磁頭/磁區）定址，LBA 只要給一個磁區編號，簡單許多。
; -----------------------------------------------------------------------------
read_sectors:
    mov [dap.lba], eax
    mov [dap.count], cx
    mov [dap.segment], dx
    mov si, dap                 ; DS:SI = DAP 位址
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc .error                   ; CF = 1 代表讀取失敗
    ret
.error:
    mov si, msg_disk_error
    call print_string
.hang:
    hlt
    jmp .hang

; -----------------------------------------------------------------------------
; print_string：印出以 0 結尾的字串（DS:SI），使用 BIOS int 0x10, AH=0x0E
; -----------------------------------------------------------------------------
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

; -----------------------------------------------------------------------------
; 資料
; -----------------------------------------------------------------------------
boot_drive:     db 0
msg_boot:       db "[boot] Loading loader from disk...", 13, 10, 0
msg_disk_error: db "[boot] Disk read error!", 13, 10, 0

align 4
dap:
    db 0x10                     ; 封包大小
    db 0                        ; 保留
.count:   dw 0                  ; 磁區數
.offset:  dw 0                  ; 目的地 offset（固定 0）
.segment: dw 0                  ; 目的地 segment
.lba:     dq 0                  ; 起始 LBA

times 510 - ($ - $$) db 0
dw 0xAA55
