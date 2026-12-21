/*
 * hello —— 第一個「放在磁碟上」的程式
 * ---------------------------------------------------------------------------
 * 它不是嵌入在核心裡，而是一個獨立的檔案，存放在 miniFS 中。
 * 在 shell 輸入 hello 時，核心才從磁碟讀進來執行。
 * 用法：hello [任何文字]
 */
#include "ulib.h"

int main(const char *args)
{
    printf("Hello from a program loaded from disk!\n");
    printf("  main() is at 0x%lx (the shell lives at 0x40000000)\n", (uint64_t)main);

    if (*args)
        printf("  arguments: \"%s\"\n", args);
    else
        printf("  no arguments (try: hello foo bar)\n");
    return 0;
}
