/*
 * counter —— 每秒印一次計數，用來示範多工與 sleep
 * ---------------------------------------------------------------------------
 * 在背景執行（counter &）時，shell 仍然可以正常輸入命令；
 * sleep 期間這個行程是 BLOCKED，完全不佔用 CPU。
 * 用法：counter [次數]（預設 10）
 */
#include "ulib.h"

int main(const char *args)
{
    int times = *args ? atoi(args) : 10;
    int pid = getpid();

    for (int i = 1; i <= times; i++) {
        printf("[counter pid %d] %d/%d\n", pid, i, times);
        sleep_ticks(100);                   /* 100 ticks = 1 秒 */
    }
    return 0;
}
