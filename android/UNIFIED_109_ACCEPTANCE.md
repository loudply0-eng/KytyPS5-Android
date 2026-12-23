# Unified Android 1.0.9 acceptance criteria

Status: requirements only; not evidence of implementation.

- Preserve production application ID, signing certificate, updater channel and in-place upgrade from 1.0.8. Recover and compare standalone 0.1.5 source, including colored icon and settings, before integration.
- Support portrait, landscape and automatic orientation. Every library, settings, diagnostics, help and updater action must be reachable in both orientations; use scrolling and adaptive layouts, preserve state on rotation, test small screens and Arabic RTL.
- Provide Arabic and English beginner walkthrough, searchable help and contextual explanations for every actual setting: purpose, default, performance impact, compatibility, risks and reset. Do not expose fictitious engine options.
- Direct read-only PKG/FPKG mounting for supported lawful unencrypted packages; report unsupported encryption, compression and SELF formats explicitly. No extension-only success claims.
- Persistent per-launch diagnostics: sanitized title/format, build and engine revision, device ABI/GPU, package probe, loader, CPU translation and graphics stages where instrumented; distinguish missing telemetry from success. Bound log sizes, retain across process death, allow review, copy, TXT export, share and deletion. No credentials, keys or private paths in exports.
- Require native ARM64 CI, unit tests, orientation and RTL UI tests, original certificate and package identity checks, and real-device supported-package launch evidence before claiming compatibility. No production publication until validated.
