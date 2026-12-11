# Option P driver provenance and reproducibility review

- **Date:** 2026-12-11
- **Subject:** the exact Mesa NVK archive used by the V01–V06 hardware probes
- **Artifact:** `nvk-switch-mesa-25.0.7-r1`, `lib/libvulkan.a`, 27,235,516 B
- **Verdict:** integrity **verified**; source lineage **traceable**; source-to-binary **reproducibility not established**; licensing **MIT/permissive for this lineage**, no GPL-2.0 obligation found.

This review answers whether the tested prebuilt driver can be traced and rebuilt. It does not accept the driver for production; ADR 0003 remains proposed.

---

## 1. Published release

| Field | Value | Evidence |
|---|---|---|
| Repository | `https://github.com/jhuz0/nvk-switch` | public GitHub API |
| Release tag | `nvk-switch-mesa-25.0.7-r1` | release API |
| Published | 2026-07-25T04:04:40Z | release API |
| Release body | "Built from nxvk `switch-mesa-25.0.7` (Mesa 25.0.7)" | release body |
| Build run | `https://github.com/jhuz0/nvk-switch/actions/runs/30142928043` | release body + Actions API |
| Run result | `Build NVK libvulkan.a (Switch)`, completed, success, 2026-07-25T03:49:06Z | Actions API |
| Packaging head SHA | `080a647b0eb448631874da25d26826d491ddcf33` | Actions API |
| Assets | `libvulkan.a` (27,235,516 B), `nvk-switch-25.0.7.tar.xz` (3,091,612 B) | release API |

Published SHA-256 and the local copies:

| Artifact | Published SHA-256 | Local SHA-256 | Match |
|---|---|---|---|
| `nvk-switch-25.0.7.tar.xz` | `4AB244F982DC078AAFF8C58640D7CF8A0F3AB43BBF2DAADFD00C02FBF352AF86` | same | **yes** |
| `libvulkan.a` | `FF65A74B46FE749F6BE73EAC3C8968D70E312C7646F815F26B69F4AA35737D26` | same | **yes** |

The release page and the packaged `libvulkan.a.sha256` agree with the GitHub asset
digest. A matching checksum proves the local bytes equal that published value; it
does not prove a source-to-binary relationship.

## 2. Source lineage

| Layer | Pin | Status |
|---|---|---|
| Mesa | 25.0.7 | named by the `nxvk` ref and release body |
| nxvk | `PalindromicBreadLoaf/nxvk` ref `switch-mesa-25.0.7` | release body names the ref |
| nxvk commit observed 2026-12-11 | `96e6e7bb05bdd9ca2fb6055b730e7ce36ed3e03d` (committed 2026-07-07) | branch head, **not** independently asserted as the build-time SHA |
| Packaging workflow | `.github/workflows/build-nvk.yml` at `080a647b…` | fetched from the repository |
| Container | `devkitpro/devkita64:latest` | mutable tag, **not** digest-pinned |
| Host packages | Ubuntu `llvm-15`, `clang-15`, `libclc-15`, `spirv-tools`, `glslang-tools`, `meson>=1.4`, `mako`, `pyyaml` | versions not pinned |
| SPIRV-Tools | source build `v2024.4` | tag pinned; dependency headers pinned from `DEPS` |
| Rust | `rustup` nightly, `rust-src`; `bindgen-cli`, `cbindgen` from crates.io | **not** version-pinned |
| Expat | devkitPro `switch-libexpat` portlib | portlib version not pinned |
| Newlib gaps | `nxvk/switch/smoke/nvk_compat.c` | part of nxvk tree |

The workflow builds `libnvk.a` from the nxvk tree, then repackages it with
`libnouveau_codegen.a` and the other Mesa support archives, `libexpat.a`, a
loaderless `vkGetInstanceProcAddr` shim, and `nvk_compat.o`. **The published
`libvulkan.a` is a packaging product, not a stock Mesa artifact.** Mesa does not
produce a `libvulkan.a` target. Any source build must reproduce this packaging
step to be comparable.

## 3. Build patches and environment

The workflow carries no patch to Mesa or nxvk; it builds the named nxvk ref as-is.
The environment-specific steps are:

1. Ubuntu `devkitpro/devkita64:latest` container.
2. SPIRV-Tools `v2024.4` built from source and preferred through `PKG_CONFIG_PATH`.
3. Rust nightly + `bindgen-cli` + `cbindgen`.
4. `/work` symlink to satisfy nxvk's hard-coded cross paths.
5. Cross include/libdrm overlays from the nxvk tree.
6. `libdl.a` stub; `libexpat.a` from devkitPro.
7. `ld -r --whole-archive libnvk.a` + support archives + expat.
8. Localize all strong globals except `vkGetInstanceProcAddr`,
   `vk_icdGetInstanceProcAddr`, `vk_icdNegotiateLoaderICDInterfaceVersion`,
   `vk_icdGetPhysicalDeviceProcAddr`, `vk_common_GetDeviceProcAddr`; add the
   loaderless shim and `nvk_compat.o`.
9. The shim sets `NVK_I_WANT_A_BROKEN_VULKAN_DRIVER=1` and
   `MESA_SHADER_CACHE_DISABLE=1` from a constructor.

The project's loaderless dispatch (`switch/experiments/rt64-vk/vk_loader.cpp`)
uses `vk_icdGetInstanceProcAddr`; it does not add a second shim.

## 4. Licensing

`NOTICE.md` in the archive states:

- **Mesa / NVK / NAK / NIL / NIR / vtn / mesa_util** — MIT and other permissive
  licenses; see Mesa's `docs/license.rst`.
- **nxvk** — MIT, Copyright 2026 PalindromicBreadLoaf.
- **Expat** — MIT.
- **libnx** — ISC.
- **Packaging scripts and documentation** — MIT, Copyright 2026 jhuz0.

The `nvk-switch` repository `LICENSE` is the MIT text and explicitly says the
published `libvulkan.a` is a build of Mesa/nxvk/expat and that their notices are
in `NOTICE.md`. No GPL-2.0-or-later file was found in this 25.0.7 lineage. That
is materially different from the ADR's warning about **nxvk 26.x**, which is
GPL-2.0-or-later; this archive is not that lineage.

The owner's public-repository rule still forbids committing the binary or any
driver archive. This review is local-only evidence.

## 5. Reproducibility verdict

| Question | Answer |
|---|---|
| Can the tested bytes be verified against a published value? | **Yes** — both SHA-256 values match. |
| Is the source lineage named? | **Yes** — nxvk `switch-mesa-25.0.7`, Mesa 25.0.7; branch head observed at `96e6e7b`. |
| Is the exact build-time nxvk commit asserted by the release? | **No** — only a mutable branch name is in the release body. |
| Is the build environment fully pinned? | **No** — `devkita64:latest`, Ubuntu package versions, Rust nightly, bindgen/cbindgen, expat portlib. |
| Is `SOURCE_DATE_EPOCH` or another deterministic-build control used? | **No** in the workflow. |
| Is the binary a stock Mesa artifact? | **No** — it is a repackaging of `libnvk.a`, support archives, expat, a shim and `nvk_compat.o`. |
| Can the project rebuild a comparable binary locally? | **Practical but heavy:** devkitPro container, Rust nightly + bindgen/cbindgen, LLVM/SPIRV-Tools, expat, the nxvk tree. It must be treated as a **new artifact** and re-run V01–V06. |
| Does a rebuild guarantee identical behaviour? | **No** — a different compiler, Rust nightly, Mesa commit or packaging order must be re-tested; the tested driver's behaviour cannot be inherited. |

## 6. Option P vs Option A

| Criterion | Option P (tested) | Option A (`mesa-switch` @ `4a04094`, per ADR) |
|---|---|---|
| Tested on this console | **Yes** — V01–V06 evidence | **No** |
| Artifact | Prebuilt `libvulkan.a` with published hashes | Source build; prerequisites in `option-a-requirements.md` |
| Source lineage | `nxvk` `switch-mesa-25.0.7`, Mesa 25.0.7 | Different `mesa-switch` lineage; not the tested binary |
| Build weight | devkitPro container + Rust nightly + LLVM/SPIRV-Tools + expat | Audited earlier as heavier/blocked on explicit prerequisite approval |
| Licensing | MIT/permissive for this 25.0.7 lineage | Per ADR; must be re-checked for the exact future pin |
| Reproducibility | Traceable, not deterministic | Not established; not built here |
| Can it inherit tested behaviour? | **Yes**, the tested bytes are the release bytes | **No** — new source, new artifact, new V01–V06 gate |

**Recommendation (not an ADR decision):** keep Option P as the experimental
candidate. Before production selection, either:

1. Reproduce the `nxvk` commit `96e6e7b` in a digest-pinned container with pinned
   Rust/bindgen/cbindgen/SPIRV-Tools/expat and `SOURCE_DATE_EPOCH`, then re-run
   V01–V06 on the rebuilt artifact; or
2. Accept the published artifact with this provenance record, explicitly
   accepting that it is not source-reproducible.

Option A remains a fallback only. It is not on the critical path while the
tested Option P artifact passes the gate, and its prerequisites are not
installed or approved.

## 7. Open items

- The exact nxvk SHA used by run 30142928043 is not in the release metadata.
  A production pin must use a commit, not a branch name.
- The packaging workflow's container tag and host dependencies need digest/version
  pins before a rebuild can be called reproducible.
- The project has not built Option P from source. That is a separate, owner-gated
  task with a new artifact identity and a full hardware re-test.
- No driver binary may be committed or redistributed from this repository.
