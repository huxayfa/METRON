# ADR 0005: Static allocation for kernel objects

- Status: accepted
- Date: 2026-12-23

## Context

A kernel can allocate core objects dynamically (heap) or statically at
compile time. Dynamic allocation gives flexibility but introduces
fragmentation, failure paths and unpredictable latency in critical
paths.

## Decision

Core kernel objects -- task control blocks, task stacks, ready queues,
timer list nodes, trace ring, deferred queue -- are statically sized at
compile time (`include/metron/config.h`). A separate small bounded heap
exists only for optional objects and test scaffolding.

## Rationale

- Predictable memory behavior: no allocation in scheduling or interrupt
  paths, no fragmentation of kernel memory.
- Exhaustion is a configuration error visible at task creation
  (`MT_ERR_NOMEM`), not a runtime surprise in a critical section.
- The whole memory footprint is inspectable from the ELF.

## Consequences

- Maximum task/timer/trace counts are compile-time constants.
- Applications must size their workload at build time (common in small
  RTOS deployments).
- The optional heap keeps its own documented failure semantics
  (returns NULL, counts failures).
