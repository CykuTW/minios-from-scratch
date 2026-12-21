/*
 * hello —— 放在磁碟上的程式
 * ---------------------------------------------------------------------------
 * 第 16 章：每個行程有自己的位址空間。hello 和 shell 都連結在 0x40000000，
 * 虛擬位址完全相同，卻各自對應到不同的實體記憶體，互不干擾。
 * 用法：hello [任何文字]
 */
#include "ulib.h"

int main(const char *args)
{
    printf("Hello from a program loaded from disk! I am process %d.\n", getpid());
    printf("  main() is at 0x%lx -- the shell uses these same addresses,\n", (uint64_t)main);
    printf("  but in a different address space (different page tables).\n");

    if (*args)
        printf("  arguments: \"%s\"\n", args);
    else
        printf("  no arguments (try: hello foo bar)\n");
    return 0;
}
