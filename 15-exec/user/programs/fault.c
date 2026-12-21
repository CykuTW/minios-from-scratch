/*
 * fault —— 故意存取核心記憶體的程式
 * ---------------------------------------------------------------------------
 * 核心會攔下這個分頁錯誤，終止程式（結束碼 -1），然後回到 shell。
 * 與 shell 內建的 crash 命令不同：當掉的是程式，shell 本身不受影響。
 */
#include "ulib.h"

int main(const char *args)
{
    (void)args;
    puts("fault: writing to kernel memory at 0x10000...\n");
    *(volatile int *)0x10000 = 0;
    puts("fault: this line is never printed\n");
    return 0;
}
