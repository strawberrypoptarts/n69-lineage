# Contributing to the N69 device port

First-generation iPhone SE with the TSMC A9 (S8003). The Samsung N69u is outside this port. Keep the 16 KB arm64 ABI and the experimental PowerVR image distinct from the software graphics build.

## Device builds by RAM

| Physical RAM | LineageOS | Android | Examples |
| --- | --- | --- | --- |
| 4 GB or more | 22.2 | Android 15 | iPhone XS, iPad Pro 12.9-inch (2015) |
| 2–3 GB | 22.2 | Android 15 Go | iPhone 6s, iPad 7 |
| 1 GB | 19.1 | Android 12L | iPhone 5s, iPad 4 |
| 512 MB | 15.1 | Android 8.1 Oreo | iPhone 4s, iPad 2 |

Confirm the exact variant and its installed physical RAM before choosing a build. Storage capacity, free memory, CPU architecture and page size cannot override the table. If RAM is unknown, falls outside these tiers or conflicts with the build, stop and report the discrepancy. Examples show targets only. Check board support separately.

Every 512 MB device requires LineageOS 15.1 (Android 8.1 Oreo) with [Oreo’s low-memory defaults](https://github.com/LineageOS/android_build/blob/lineage-15.1/target/product/go_defaults_common.mk). Every 1 GB device requires LineageOS 19.1 (Android 12L) with low-memory optimizations. For both tiers, inherit `go_defaults.mk` before the base product and verify `ro.config.low_ram=true` before packaging. For 12L, also set `PRODUCT_TYPE := go`. Keep the public names Android 8.1 Oreo and Android 12L.

## Working with an AI coding agent

Open your fork in a coding agent and ask it to read [AGENTS.md](AGENTS.md). Give it one question and the smallest redacted example that illustrates it. Try this prompt.

> Investigate why the N69 backlight responds but the Android brightness slider still needs verification. Trace the slider through the light service to the backlight driver. Propose a repeatable test on S8003.

Review the diff and test output before submitting. Mention what the agent did and what you verified yourself. For a phone trial, follow the [bring-up guide](https://gardendroid.github.io/bring-up.html) and include the board, build and observed behavior.

## Report a result

Check the [device directory](https://gardendroid.github.io/devices/iphonese1.html), then [file a report](https://github.com/GardenDroid/gardendroid/issues/new). Include board, capacity, iOS version, host OS, image tag, steps, expected result, observed result and repeat count. For a quirk, give the trigger, symptom and recovery. Redact private information before sharing evidence.

## Submit a patch

1. Fork this repository and create a branch from main. Keep the change focused on one issue.
2. Run `python3 -m unittest discover tests` from the repository root. For graphics changes, include the image tag, renderer and whether visible artifacts reproduce. For storage changes, test rejection on mismatched boards and preserve the no-resize default.
3. List what passed on a host, in QEMU and on a phone separately. Include recovery instructions for installation changes.
4. Open a pull request against this GardenDroid repository. Link related changes and disclose AI assistance. If feature status changed, update the [device data](https://github.com/GardenDroid/gardendroid.github.io/tree/main/data) with evidence.

[New board guide](https://gardendroid.github.io/bring-up.html) · [Other ways to contribute](https://gardendroid.github.io/contribute.html)
