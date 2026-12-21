#ifndef PIC_H
#define PIC_H

#include <stdint.h>

#define PIC_IRQ_BASE 32     /* IRQ 0 對應到中斷向量 32 */

void pic_init(void);
void pic_unmask(int irq);
void pic_send_eoi(int irq);

#endif
