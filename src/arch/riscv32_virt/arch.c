/*
 * METRON RISC-V 32-bit port for QEMU virt.
 *
 * Runs in M-mode. There is no user mode, no MMU and no FPU use in the
 * kernel (soft-float ABI, no floating point instructions). Interrupts
 * are non-nested: the trap entry runs with mstatus.MIE cleared by
 * hardware and mret restores the interrupted state.
 *
 * Context switches happen only in the trap handler: blocking kernel
 * calls execute `ecall`, and timer interrupts arrive through mtvec.
 * The handler chooses the next task and returns its saved trap frame.
 */
#include <string.h>

#include "internal.h"
#include "platform.h"

#define MT_FRAME_WORDS 34

typedef struct mt_trap_frame {
    uint32_t w[MT_FRAME_WORDS];
} mt_trap_frame_t;

#define MT_FRAME_MEPC 31
#define MT_FRAME_MSTATUS 32
#define MT_FRAME_A0 9
#define MT_FRAME_RA 0
#define MT_FRAME_SP 1

extern void mt_trap_entry(void);
extern void mt_arch_resume(uintptr_t frame) __attribute__((noreturn));

/* ---- console ---------------------------------------------------------- */

void mt_arch_putc(char c)
{
    mt_uart_putc(c);
}

/* ---- platform init ----------------------------------------------------- */

void mt_arch_init(void)
{
    mt_uart_init();
    __asm__ volatile("csrw mtvec, %0" ::"r"((uintptr_t)mt_trap_entry));
    __asm__ volatile("csrs mie, %0" ::"r"(MT_MIE_MTIE | MT_MIE_MSIE));
    mt_arch_irq_disable();
    mt_clint_set_mtimecmp(UINT64_MAX);
}

/* ---- interrupt state ---------------------------------------------------- */

uintptr_t mt_arch_irq_save(void)
{
    uintptr_t mstatus;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(mstatus));
    return mstatus;
}

void mt_arch_irq_restore(uintptr_t key)
{
    __asm__ volatile("csrw mstatus, %0" ::"r"(key));
}

void mt_arch_irq_enable(void)
{
    __asm__ volatile("csrsi mstatus, 8");
}

void mt_arch_irq_disable(void)
{
    __asm__ volatile("csrci mstatus, 8");
}

bool mt_arch_irq_enabled(void)
{
    uintptr_t mstatus;
    __asm__ volatile("csrr %0, mstatus" : "=r"(mstatus));
    return (mstatus & MT_MSTATUS_MIE) != 0;
}

/* ---- time base ----------------------------------------------------------- */

mt_time_t mt_arch_time_now(void)
{
    return (mt_time_t)mt_clint_time_ns();
}

void mt_arch_timer_set(mt_time_t deadline)
{
    if (deadline == 0) {
        mt_clint_set_mtimecmp(UINT64_MAX);
        return;
    }
    uint64_t ticks = (deadline + (MT_NS_PER_TICK - 1)) / MT_NS_PER_TICK;
    uint64_t now = mt_clint_time_ticks();
    if (ticks <= now) {
        ticks = now + 1; /* never program a deadline in the past */
    }
    mt_clint_set_mtimecmp(ticks);
}

void mt_arch_timer_ack(void)
{
    /* The CLINT timer interrupt is level-triggered on mtime >= mtimecmp;
     * the timer subsystem reprograms mtimecmp, which clears it. */
}

void mt_arch_timer_enable(void)
{
    __asm__ volatile("csrs mie, %0" ::"r"(MT_MIE_MTIE));
}

/* ---- trap handling -------------------------------------------------------- */

uintptr_t mt_trap_handler(mt_trap_frame_t *frame)
{
    uintptr_t cause;
    __asm__ volatile("csrr %0, mcause" : "=r"(cause));

    /* Record where this task's context lives so the scheduler can
     * restore it later. */
    mt_k.current->sp = (uintptr_t)frame;

    if (cause & (1u << (sizeof(uintptr_t) * 8 - 1))) {
        uint32_t code = (uint32_t)(cause & ~((uintptr_t)1 << (sizeof(uintptr_t) * 8 - 1)));
        switch (code) {
        case MT_CAUSE_M_TIMER_IRQ:
            mt_irq_enter(MT_IRQ_TIMER);
            mt_timer_irq();
            mt_irq_exit();
            break;
        case MT_CAUSE_M_SOFT_IRQ:
            mt_clint_clear_soft_irq();
            mt_irq_enter(MT_IRQ_SOFT);
            mt_irq_dispatch(MT_IRQ_SOFT);
            mt_irq_exit();
            break;
        case MT_CAUSE_M_EXT_IRQ:
            mt_irq_enter(MT_IRQ_EXTERNAL);
            mt_irq_dispatch(MT_IRQ_EXTERNAL);
            mt_irq_exit();
            break;
        default:
            mt_panic("unexpected interrupt cause %u", code);
        }
    } else {
        switch (cause) {
        case MT_CAUSE_ECALL_M:
            /* Kernel scheduling point (block, yield, suspend, exit).
             * Resume after the ecall, not on it. */
            frame->w[MT_FRAME_MEPC] += 4;
            break;
        case MT_CAUSE_BREAKPOINT:
            mt_panic("breakpoint at %p", (void *)frame->w[MT_FRAME_MEPC]);
            break;
        case MT_CAUSE_ILLEGAL_INSN:
            mt_panic("illegal instruction at %p",
                     (void *)frame->w[MT_FRAME_MEPC]);
            break;
        case MT_CAUSE_LOAD_FAULT:
            mt_panic("load fault at %p", (void *)frame->w[MT_FRAME_MEPC]);
            break;
        case MT_CAUSE_STORE_FAULT:
            mt_panic("store fault at %p", (void *)frame->w[MT_FRAME_MEPC]);
            break;
        default:
            mt_panic("unexpected trap %u at %p", (unsigned)cause,
                     (void *)frame->w[MT_FRAME_MEPC]);
        }
    }

    struct mt_task *next = mt_sched_next();
    return next->sp;
}

/* ---- scheduling mechanism -------------------------------------------------- */

void mt_arch_task_init(struct mt_task *task)
{
    uintptr_t top = ((uintptr_t)task->stack_base + task->stack_size) &
                    ~(uintptr_t)15;
    mt_trap_frame_t *f =
        (mt_trap_frame_t *)(top - sizeof(mt_trap_frame_t));
    memset(f, 0, sizeof(*f));
    f->w[MT_FRAME_RA] = (uint32_t)(uintptr_t)mt_task_exit;
    f->w[MT_FRAME_SP] = (uint32_t)top;
    f->w[MT_FRAME_A0] = (uint32_t)(uintptr_t)task->arg;
    f->w[MT_FRAME_MEPC] = (uint32_t)(uintptr_t)task->entry;
    /* MPP=M, MPIE=1, MIE=0: mret enables interrupts *after* all
     * registers are restored (MIE <- MPIE). */
    f->w[MT_FRAME_MSTATUS] = MT_MSTATUS_MPP_M | MT_MSTATUS_MPIE;
    task->sp = (uintptr_t)f;
}

void mt_arch_schedule(void)
{
    /* Trap into the scheduler; resumes here when the task runs again. */
    __asm__ volatile("ecall");
}

void mt_arch_start(struct mt_task *first)
{
    mt_arch_resume(first->sp);
}

void mt_arch_idle(void)
{
    __asm__ volatile("wfi");
}

void mt_arch_raise_soft_irq(void)
{
    mt_clint_trigger_soft_irq();
}

void mt_arch_halt(int status)
{
    volatile uint32_t *finisher = (volatile uint32_t *)MT_TEST_FINISHER;
    *finisher = (status == 0) ? 0x5555u : 0x3333u;
    for (;;) {
        __asm__ volatile("wfi");
    }
}

bool mt_arch_is_sim(void)
{
    return false;
}

void mt_arch_checkpoint(void)
{
    __asm__ volatile("" ::: "memory");
}
