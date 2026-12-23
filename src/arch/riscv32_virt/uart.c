/*
 * 16550-compatible UART driver for QEMU virt (polled output).
 */
#include "internal.h"
#include "platform.h"

#define UART_THR 0
#define UART_LSR 5
#define UART_LSR_THRE 0x20

void mt_uart_init(void)
{
    /* QEMU does not require baud programming; nothing to configure for
     * polled TX. Kept as a hook for real hardware. */
}

static void uart_raw_putc(char c)
{
    volatile uint8_t *uart = (volatile uint8_t *)MT_UART0_BASE;
    while ((uart[UART_LSR] & UART_LSR_THRE) == 0) {
    }
    uart[UART_THR] = (uint8_t)c;
}

void mt_uart_putc(char c)
{
    if (c == '\n') {
        uart_raw_putc('\r');
    }
    uart_raw_putc(c);
}
