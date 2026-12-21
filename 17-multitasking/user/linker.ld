/*
 * 所有使用者程式（shell 與 user/programs/*）共用的連結腳本。
 * 第 16 章起每個行程有自己的位址空間，所以大家都可以從 0x40000000 開始
 * （必須與 kernel/process.h 的 USER_BASE 一致）。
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

/* 核心只對應了 64 KB 給程式碼與資料（kernel/process.h 的 USER_CODE_PAGES） */
ASSERT(__user_end <= 0x40010000, "user program is too large")
