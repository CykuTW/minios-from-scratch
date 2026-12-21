/*
 * wc —— 計算檔案的行數、字數與位元組數（類似 Unix 的 wc）
 * ---------------------------------------------------------------------------
 * 示範程式也能使用檔案系統的系統呼叫。
 * 用法：wc <file>
 */
#include "ulib.h"

int main(const char *args)
{
    if (*args == '\0') {
        puts("usage: wc <file>\n");
        return 1;
    }

    char buf[256];
    uint32_t offset = 0, lines = 0, words = 0;
    int in_word = 0;

    for (;;) {
        int64_t n = file_read(args, offset, buf, sizeof(buf));
        if (n < 0) {
            printf("wc: %s: no such file\n", args);
            return 1;
        }
        if (n == 0)
            break;
        for (int64_t i = 0; i < n; i++) {
            char c = buf[i];
            if (c == '\n')
                lines++;
            if (c == ' ' || c == '\n' || c == '\t') {
                in_word = 0;
            } else if (!in_word) {      /* 從空白進入非空白 = 新的一個字 */
                in_word = 1;
                words++;
            }
        }
        offset += (uint32_t)n;
    }

    printf("%u lines, %u words, %u bytes  %s\n", lines, words, offset, args);
    return 0;
}
