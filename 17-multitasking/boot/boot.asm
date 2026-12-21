; =============================================================================
; 開機磁區（MBR）—— 載入 loader 與 kernel
; -----------------------------------------------------------------------------
; 第 5 章起，MBR 除了載入 loader，也負責把 C 語言核心載入記憶體。
; 為什麼不在 loader 裡載入 kernel？因為讀磁碟要用 BIOS，而 BIOS 只能在真實模式
; 下呼叫；在 MBR 裡一次讀完最簡單。
;
; 磁碟映像檔配置：
;   LBA 0           : boot.bin   (512 bytes)
;   LBA 1 ~ 4       : loader.bin (2 KB)
;   LBA 5 ~ 5+N-1   : kernel.bin (最多 KERNEL_SECTORS 個磁區)
;
; 記憶體配置：
;   0x7C00  : 本檔
;   0x8000  : loader
;   0x10000 : kernel（kernel 的連結位址也是 0x10000，見 kernel/linker.ld）
; =============================================================================

[bits 16]
[org 0x7C00]

LOADER_SEG      equ 0x0800      ; 0x0800:0000 = 0x8000
LOADER_LBA      equ 1
LOADER_SECTORS  equ 4

KERNEL_SEG      equ 0x1000      ; 0x1000:0000 = 0x10000
KERNEL_LBA      equ 5
KERNEL_SECTORS  equ 96          ; 48 KB，對目前的核心綽綽有餘（Makefile 會檢查大小）

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti

    mov [boot_drive], dl

    mov si, msg_boot
    call print_string

    ; 載入 loader
    mov eax, LOADER_LBA
    mov cx, LOADER_SECTORS
    mov dx, LOADER_SEG
    call read_sectors

    ; 載入 kernel
    mov eax, KERNEL_LBA
    mov cx, KERNEL_SECTORS
    mov dx, KERNEL_SEG
    call read_sectors

    mov dl, [boot_drive]
    jmp 0x0000:0x8000

; -----------------------------------------------------------------------------
; read_sectors：BIOS int 0x13, AH=0x42（LBA 擴充讀取）
;   輸入：EAX = 起始 LBA，CX = 磁區數（<= 127），DX = 目的段落（offset 為 0）
; -----------------------------------------------------------------------------
read_sectors:
    mov [dap.lba], eax
    mov [dap.count], cx
    mov [dap.segment], dx
    mov si, dap
    mov ah, 0x42
    mov dl, [boot_drive]
    int 0x13
    jc .error
    ret
.error:
    mov si, msg_disk_error
    call print_string
.hang:
    hlt
    jmp .hang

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

boot_drive:     db 0
msg_boot:       db "[boot] Loading loader and kernel...", 13, 10, 0
msg_disk_error: db "[boot] Disk read error!", 13, 10, 0

align 4
dap:
    db 0x10
    db 0
.count:   dw 0
.offset:  dw 0
.segment: dw 0
.lba:     dq 0

times 510 - ($ - $$) db 0
dw 0xAA55
