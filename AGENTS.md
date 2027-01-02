# N69 device port

## Device builds by RAM

| Physical RAM | LineageOS | Android | Examples |
| --- | --- | --- | --- |
| 4 GB or more | 22.2 | Android 15 | iPhone XS, iPad Pro 12.9-inch (2015) |
| 2–3 GB | 22.2 | Android 15 Go | iPhone 6s, iPad 7 |
| 1 GB | 19.1 | Android 12L | iPhone 5s, iPad 4 |
| 512 MB | 15.1 | Android 8.1 Oreo | iPhone 4s, iPad 2 |

Confirm the exact variant and its installed physical RAM before choosing a build. Storage capacity, free memory, CPU architecture and page size cannot override the table. If RAM is unknown, falls outside these tiers or conflicts with the build, stop and report the discrepancy. Examples show targets only. Check board support separately.

Every 512 MB device requires LineageOS 15.1 (Android 8.1 Oreo) with [Oreo’s low-memory defaults](https://github.com/LineageOS/android_build/blob/lineage-15.1/target/product/go_defaults_common.mk). Every 1 GB device requires LineageOS 19.1 (Android 12L) with low-memory optimizations. For both tiers, inherit `go_defaults.mk` before the base product and verify `ro.config.low_ram=true` before packaging. For 12L, also set `PRODUCT_TYPE := go`. Keep the public names Android 8.1 Oreo and Android 12L.

Read README.md and CONTRIBUTING.md before editing. First-generation iPhone SE with the TSMC A9 (S8003). The Samsung N69u is outside this port. Keep the 16 KB arm64 ABI and the experimental PowerVR image distinct from the software graphics build.

Run `python3 -m unittest discover tests` from the repository root. For graphics changes, include the image tag, renderer and whether visible artifacts reproduce. For storage changes, test rejection on mismatched boards and preserve the no-resize default.

Keep builds, emulated tests and hardware claims distinct. Preserve board checks and typed confirmations. Do not write to a device, publish a release or submit upstream changes without explicit authorization. Never commit Apple firmware, device identifiers, keys, raw logs or calibration data. Follow nested instructions when working in a subdirectory.

## Working with a contributor

For display changes, identify the graphics build and distinguish a service responding from a visible change on the panel. Ask the tester for the starting value, action and observed result.

Use the [AI-assisted bring-up guide](https://gardendroid.github.io/bring-up.html) for hardware trials. Before a trial, explain what the test changes and how to recover. Get the operator’s approval before booting or writing to the phone. In your handoff, list the files changed, commands run, results, skipped checks and the next observation needed.
