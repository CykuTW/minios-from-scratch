/*
 * spin —— 不呼叫 sleep、一直佔著 CPU 計算的程式，用來示範「搶佔」
 * ---------------------------------------------------------------------------
 * 它從不主動交出 CPU，但計時器中斷每 10 ms 會強制切換到其他行程。
 * 同時在背景跑兩個（spin A & 再 spin B &），輸出會交錯出現，shell 也照樣能用。
 * 用法：spin [字元]
 */
#include "ulib.h"

int main(const char *args)
{
    char c = *args ? args[0] : '*';

    for (int round = 0; round < 20; round++) {
        /* 純計算的忙碌迴圈，volatile 避免編譯器把它最佳化掉 */
        for (volatile uint32_t i = 0; i < 30000000; i++)
            ;
        putchar(c);
    }
    putchar('\n');
    return 0;
}
