/*
 * Shell 的連結腳本：程式從使用者空間的起點 0x40000000 開始
 * （必須與 kernel/user.h 的 USER_BASE 一致）
 */
ENTRY(_start)

SECTIONS
{
    . = 0x40000000;

    .text   : { *(.text.entry) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data   : { *(.data .data.*) }
    .bss    : { *(.bss .bss.*) *(COMMON) }

    __user_end = .;

    /DISCARD/ : { *(.eh_frame) *(.comment) *(.note*) }
}

/* 核心只對應了 64 KB 給程式碼與資料（kernel/user.h 的 USER_CODE_PAGES） */
ASSERT(__user_end <= 0x40010000, "user program is too large")
