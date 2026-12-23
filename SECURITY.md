# Security policy

## Scope

METRON is a research RTOS that runs privileged application code in a
single address space with no isolation between tasks. It is **not**
hardened against hostile applications and is **not** certified for any
safety standard.

The realistic security surface of this project is:

- memory-safety bugs in the kernel (heap header checks, stack canaries,
  bounds validation of task configuration),
- denial of service through resource exhaustion (task/heap/defer/trace
  pools are bounded and failures are reported),
- information exposure through the debug UART (polled output only).

The threat model and failure classes are documented in
[docs/failure-model.md](docs/failure-model.md).

## Reporting a vulnerability

Please do **not** open a public issue for a suspected vulnerability.
Use GitHub's private vulnerability reporting (Security tab ->
"Report a vulnerability") on the repository, or contact the maintainer
directly.

Include: affected revision, a description, a reproducer, and the
platform/compiler/QEMU version. You will get an acknowledgement and a
coordinated disclosure timeline. There is no bug bounty.

## Supported versions

Only the `main` branch is maintained; tagged releases receive fixes at
the maintainer's discretion.
