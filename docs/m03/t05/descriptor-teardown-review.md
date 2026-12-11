# Descriptor/resource teardown review — Option P

- **Date:** 2026-12-11
- **Finding:** both tested teardown orders are **valid Vulkan**; the observed hang
  in order A is a **driver-defect candidate with an application-usage confound**,
  not a clean order comparison.
- **Workaround in force:** V04-5 uses order B (resources before the pool). V04-1
  and V04-3 still use pool-before-buffer sequences and completed, so the order
  alone is not the trigger.
- **Controlled repro:** **NOT PERFORMED** — intentionally freezing the console is
  not acceptable without a reviewed repro and recovery boundary.

---

## 1. The two sequences

Order A (observed hang):

```
destroy pipeline / shader modules
destroy descriptor pool
destroy framebuffer / render pass
destroy buffer views
destroy buffers / free memory
```

Order B (completes):

```
destroy buffers / views
destroy framebuffer / render pass
destroy descriptor pool
destroy images
```

The hang localised to `vkFreeMemory` of a buffer whose descriptor pool had
already been destroyed, with markers on every step.

## 2. Vulkan lifetime rules

- A descriptor set is destroyed when its pool is destroyed
  (`vkDestroyDescriptorPool`). Destroying the pool does not require the buffers
  or image views referenced by its sets to remain alive.
- `vkDestroyBuffer` requires that the buffer is not in use by any pending
  command buffer. It does **not** require any descriptor set that referenced it
  to still exist.
- `vkFreeMemory` requires that the memory is not in use and that all objects
  bound to it are destroyed.
- The application must ensure queue/device idleness or fence completion before
  destroying resources used by submitted commands.

The probe waits on a fence for every submit (`probe_submit`) and does not destroy
while a command buffer is pending. On that basis, **both orders A and B are legal
Vulkan usage**.

## 3. Reviewed dimensions

| Dimension | Finding |
|---|---|
| Fence completion | every `probe_submit` waits on a fence before returning |
| Pending command buffers | none; one-shot command buffers are freed after fence wait |
| Queue/device idleness | the fixtures do not submit concurrently; V04-5 waits before teardown |
| Descriptor-set lifetime | ends at pool destruction; no later set use |
| Buffer-view lifetime | views destroyed after the pool in order A; legal |
| Buffer lifetime | destroyed after the pool in order A; legal |
| Device-memory lifetime | freed after the buffer; legal |
| Allocator callbacks | all resources use the same `nullptr` allocator; no mismatch |
| Driver dispatch | the hang is inside the driver's free path, not the application |

## 4. Classification

**Confirmed driver-defect candidate.** The same API objects and the same
synchronization complete when the order changes. Nothing in the application
violates the descriptor-set, buffer-view, buffer or memory lifetime rules. The
driver's descriptor-pool teardown appears to leave a dangling reference or a
stale internal mapping that its buffer free path then walks.

This is **not** an architectural limitation of Vulkan and not a reason to reject
the Vulkan route. It is a workaroundable driver bug:

- keep order B in RT64/Plume teardown and resource churn;
- do not destroy a descriptor pool while buffers it referenced are still live if
  the driver is Option P;
- record the rule in the backend integration notes.

### 4.1 Confound found in review

V04-5 allocated an **update-after-bind descriptor layout from a pool without
`VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT`**
(now fixed in `v04.cpp`; V06 always used the correct pool flag). That is invalid
Vulkan usage (VUID-VkDescriptorSetAllocateInfo-pSetLayouts-03044). The order-A
hang therefore occurred in a program that also contained an invalid pool/layout
combination. The order-dependent driver bug is **not proven**; the correct
classification is "unexplained hang, order-dependent, with an application-usage
confound". Re-run a minimal order-A repro with a UAB pool under a reviewed
watchdog before calling it a confirmed driver defect. V04-1/V04-3 completed with
pool-before-buffer orders, which further weakens "the order alone triggers it".

## 5. What would confirm the defect

A minimal, independently reviewed fixture that:

1. creates one buffer, one buffer view and one descriptor set referencing it;
2. submits one draw/dispatch, waits on a fence, calls `vkDeviceWaitIdle`;
3. destroys the pool, then the view, then the buffer, then frees memory;
4. runs under a host watchdog with a documented recovery boundary;
5. logs every step and captures the driver's last completed call.

This was **not executed** because the console's control plane was unreliable and
the owner prohibited intentionally hard-freezing it without a recovery boundary.
The observed order-A hang and the spec analysis are enough to classify it as a
candidate, not to prove the internal driver defect.

## 6. Evidence

- `docs/m03/t05/v03-v04-hardware-results.md` §7–§8.
- `switch/experiments/rt64-vk/v04.cpp` teardown comments and traced destruction.
- Vulkan refpages:
  <https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroyDescriptorPool.html>,
  <https://docs.vulkan.org/refpages/latest/refpages/source/vkDestroyBuffer.html>,
  <https://docs.vulkan.org/refpages/latest/refpages/source/vkFreeMemory.html>.
- Mesa/NVK 25.0.7 source is available locally for a future targeted driver
  investigation; no driver patch is proposed here.
