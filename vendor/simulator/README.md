# Simulator integration

`upstream/` contains only X-com/slimestone-AI's C++ simulator and its MIT license.
`upstream.lock.json` records its immutable revision and every source hash.

The Rust build copies those sources to Cargo's output directory and applies
`adapter/hooks.patch` and `adapter/piston-move.patch`. The hooks give the adapter
access to tick and snapshot state and record the largest successful piston move.
The move hook leaves the physics rules intact. fmdb does not use upstream's
structural acceptance, hash-only equality, or burnout behavior. Each piston is
tested with a natural update and separately with the upstream two-tick starting
power pulse. The pulse ends before a self-sustaining runtime cycle can qualify.

`adapter/` is fmdb code (AGPL-3.0-only). It verifies exact translation-normalized
states, preserving event order, tick delays, and moving-block phases. Metadata,
profiling, and historical verification counters are not physical state.

Update with `fmdb simulator update --ref <ref>`. A failed patch or regression test
leaves the currently vendored version intact. Builds never fetch upstream code.
