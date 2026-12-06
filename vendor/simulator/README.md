# Simulator integration

`upstream/` contains only X-com/slimestone-AI's C++ simulator and its MIT license.
`upstream.lock.json` records its immutable revision and every source hash.

The Rust build copies those sources to Cargo's output directory and applies
`adapter/hooks.patch`. The sole hook grants our adapter access to tick and
snapshot state. Physics sources stay unchanged. fmdb does not use upstream's
structural acceptance, hash-only equality, artificial power, or burnout behavior.

`adapter/` is fmdb code (AGPL-3.0-only). It verifies exact translation-normalized
states, preserving event order, tick delays, and moving-block phases. Metadata,
profiling, and historical verification counters are not physical state.

Update with `fmdb simulator update --ref <ref>`. A failed patch or regression test
leaves the currently vendored version intact. Builds never fetch upstream code.
