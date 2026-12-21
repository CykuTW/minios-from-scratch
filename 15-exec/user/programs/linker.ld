/*
 * 檔案系統中的程式（第 15 章）的連結腳本：程式從 0x40400000 開始
 * （必須與 kernel/user.h 的 PROG_BASE 一致）
 */
ENTRY(_start)

SECTIONS
{
    . = 0x40400000;

    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) }
    .bss    : { *(.bss .bss.*) *(COMMON) }

    __prog_end = .;

    /DISCARD/ : { *(.eh_frame) *(.comment) *(.note*) }
}

/* 核心只對應了 64 KB 給程式碼與資料（kernel/user.h 的 PROG_CODE_PAGES） */
ASSERT(__prog_end <= 0x40410000, "program is too large")
