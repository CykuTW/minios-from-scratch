/*
 * 核心連結腳本（linker script）
 * ---------------------------------------------------------------------------
 * 告訴連結器：程式要放在哪個位址、各區段的排列順序。
 * boot.asm 把核心載入到實體位址 0x10000，loader 也跳到 0x10000，
 * 所以這裡的起始位址必須一致。
 */
ENTRY(_start)

SECTIONS
{
    . = 0x10000;

    .text : {
        *(.text.entry)          /* entry.asm 的 _start 一定要在最前面 */
        *(.text .text.*)
    }

    .rodata : { *(.rodata .rodata.*) }   /* 唯讀資料，例如字串常數 */

    .data : { *(.data .data.*) }         /* 有初值的全域變數 */

    .bss : {                             /* 未初始化的全域變數（entry.asm 會清零） */
        __bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end = .;
    }

    __kernel_end = .;

    /* 不需要的區段：除錯用的例外展開資訊、編譯器註記等 */
    /DISCARD/ : { *(.eh_frame) *(.comment) *(.note*) }
}

/* 核心（含 .bss）不能長到 0x80000 以上，那附近有 loader 的暫用堆疊與 BIOS 資料 */
ASSERT(__kernel_end <= 0x80000, "kernel is too large")
