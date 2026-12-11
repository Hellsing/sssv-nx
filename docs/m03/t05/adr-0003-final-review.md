# ADR 0003A/0003B — final architect review (2026-12-11)

- **Reviewer:** ECC `architect` subagent, independent of the implementation.
- **Inputs:** ADR 0003A, ADR 0003B, V06 hardware record, nxlink acceptance §7,
  the earlier REVISE review, SPIR-V evidence, PROGRESS/HANDOFF.
- **New evidence considered:** V06 `113/0`; dual-source state A exact, state B
  ≤1 LSB; SPIR-V 56/56; V04 corrected regression; two complete nxlink cycles.
- **No acceptance is recorded on the owner's behalf.**

## Verdict

| ADR | Recommendation |
|---|---|
| **0003A** (RT64 + Vulkan + plume route) | **ACCEPT WITH CONDITIONS** — conditions are document/evidence-fidelity corrections, not new hardware gates |
| **0003B** (NVK driver selection/production) | **REVISE** — no driver decision; C3/C5/C6/C7 unmet; C1 was marked DONE incorrectly; acceptance contradicted 0003A |

## C1–C8 status at review

| C1 | C2 | C3 | C4 | C5 | C6 | C7 | C8 |
|---|---|---|---|---|---|---|---|
| PARTIAL | PASS (with caveats) | NOT PERFORMED | OPEN (owner) | PARTIAL | OPEN | OPEN | PARTIAL |

C1 was **PARTIAL** because 0003A lacked a single explicit gate predicate and the
patch/effort count had been dropped. Both were corrected after the review.

## Findings and disposition

1. **Cross-ADR acceptance contradiction** — 0003B said 0003A remained proposed;
   0003A said it could be accepted while 0003B stayed open. Corrected: the two are
   independent; 0003A can be accepted while 0003B remains proposed.
2. **No single gate predicate in 0003A** — added an explicit five-item predicate
   (V01/V02/V03, surviving V04, V06, SPIR-V 56/56, one nxlink cycle).
3. **C1 marked DONE while the patch/effort count was missing** — 0003B C1 set to
   PARTIAL; 0003A restores "4 RT64 files / 7 hunks, 6 plume hunks"; 0003B sizes
   C3/C5/C6/C7.
4. **ADR 0001 supersession missing** — 0003A now records the conditional
   supersession of ADR 0001's Graphics RHI and Presentation rows, without rewriting
   ADR 0001.
5. **Dual-source row cleaner than V06** — 0003A now includes state B
   `(95,48,24,7)`/`(127,64,32,7)` against derived `(96,48,24,7)`/`(128,64,32,7)`,
   the declared ±1 LSB blend tolerance, the unchanged oracle, and the uniform-per-draw
   indexing limitation.
6. **Stale SPIR-V citation** — `spirv-evidence.md` now carries the genuine
   SPIRV-Tools v2024.4 provenance/hashes and the 56/56 result (§8); the old
   "not installed / NOT PERFORMED" text is marked historical.
7. **"Not source reading" overstated** — 0003A now limits the claim to the
   resource/indexing/blend surfaces; C7 and content remain source-only.
8. **0003B teardown overstatement** — corrected to "unexplained, order-dependent
   driver-defect candidate with an application-usage confound; not proven".
9. **0003B called Option A reproducible** — corrected to "source pinned;
   reproducibility not established; not built".
10. **"Dispositioned" undefined** — defined as passed or explicitly waived in
    writing by the owner, naming the condition and residual risk.
11. **Old attachment-1 anomaly** — recorded in C2 as not reproduced under the
    one-attachment fixture and still **unclassified**; it is not a route blocker.

Secondary precision: Option P's build-time commit is not asserted (branch head
only); the 569.68 ms pipeline figure rests on one sample with clocks not read;
the "every uber pipeline" statement is source inspection while C7 is open. These
qualifications are in 0003A/0003B.

## Recommendation to the owner

Accept **0003A** only with the document conditions above (now applied). Keep
**0003B** proposed and revise/complete it: C4 is the owner's choice, C3/C5/C6/C7
are unmet, C1 is partial, and its acceptance is independent of 0003A. Do not read
V06/C2 as production readiness. The next action remains the C3 pipeline-cache
measurement and the C5 churn fixture, with C4 presented as the Option P binary
versus source-build choice.

No acceptance is recorded here; the owner decides.
