# N69 device port

Read README.md and CONTRIBUTING.md before editing. First-generation iPhone SE with the TSMC A9 (S8003). The Samsung N69u is outside this port. Keep the 16 KB arm64 ABI and the experimental PowerVR image distinct from the software graphics build.

Run `python3 -m unittest discover tests` from the repository root. For graphics changes, include the image tag, renderer and whether visible artifacts reproduce. For storage changes, test rejection on mismatched boards and preserve the no-resize default.

Keep builds, emulated tests and hardware claims distinct. Preserve board checks and typed confirmations. Do not write to a device, publish a release or submit upstream changes without explicit authorization. Never commit Apple firmware, device identifiers, keys, raw logs or calibration data. Follow nested instructions when working in a subdirectory.
