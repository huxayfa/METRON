# METRON failure model

Status: implemented. METRON is not safety-certified and must not be used
to control safety-critical equipment.

## 1. Threat and trust assumptions

- All application code is trusted and runs privileged in M-mode on the
  target. There is no isolation between tasks; a malicious task could
  overwrite the kernel.
- There is no network stack, no file system, no dynamic code loading and
  no user authentication surface.
- Inputs come from compiled-in task code and the UART is output-only
  (no RX driver), so there is no untrusted data path yet.
- The interesting failure classes are therefore *programming errors and
  resource exhaustion*, not adversarial exploitation.

## 2. Failure classes and handling

| Class | Detection | Behavior |
|---|---|---|
| Invalid task configuration | validation in `mt_task_create` | `MT_ERR_INVAL`, nothing scheduled |
| Task/stack pool exhaustion | pool scan | `MT_ERR_NOMEM` |
| Stack overflow | canary check at scheduling points / on demand | panic (traced) |
| Heap exhaustion | allocator scan | NULL, counted |
| Heap corruption / invalid free | magic check | panic |
| Timer wraparound | wrap-safe arithmetic, delay bound | correct ordering; over-long delay rejected |
| Defer queue saturation | bounded FIFO | `MT_ERR_FULL`, counted, traced |
| Trace ring saturation | ring full | oldest overwritten, loss counted |
| Invalid sync usage | owner/init checks | error codes (`MT_ERR_PERM`, `MT_ERR_INVAL`, `MT_ERR_STATE`) |
| Blocking in ISR | context check | error code / panic |
| Deadline miss | deadline timer, completion, next release | counted per job, traced, task keeps running |
| Unexpected trap | trap handler | panic with cause and `mepc` |
| Double fault during panic | panic path | prints and halts; no recovery |

## 3. Panic behavior

`mt_panic(fmt, ...)` (in `src/kernel/kernel.c`):

1. disables interrupts,
2. prints the message, the current task and its state over the UART,
3. emits a `panic` trace event,
4. calls `mt_arch_halt(-1)`.

On the target, `mt_arch_halt` writes the failure code to the SiFive test
finisher, powering QEMU off. In host failure tests the halt can be
intercepted (`mt_sim_set_panic_jmp`) so the test can assert on a
controlled fault instead of exiting.

Failure handling is bounded: there is no restart, recovery, or error
containment. A panic stops the system.

## 4. Security notes

- Debug output (trace CSV, panic dumps) is a real overhead and a
  potential information leak in a deployed system; tracing can be
  disabled (`mt_trace_enable(false)`).
- The trace ring and defer queue are bounded to avoid memory blow-up.
- Stack canaries are a debugging aid, not a security boundary.
- Do not expose the debug UART to untrusted parties.

## 5. What is not covered

- Recovery from faults, watchdog reset, fault isolation between tasks.
- Any formal security analysis or certification.
- Hardware faults (bit flips, clock drift), which are outside the model.

If METRON were ever to be considered for safety-critical use, it would
need independent hazard analysis, formal verification where appropriate,
a qualified implementation process, and the applicable certification --
none of which exist here.
