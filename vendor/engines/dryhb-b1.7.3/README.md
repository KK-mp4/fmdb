# Dryhb Minecraft Beta 1.7.3 engine

Unmodified C engine sources from [Lean-MineCraft-Model](https://github.com/Dryhb/Lean-MineCraft-Model)
are in `upstream/`. `upstream.lock.json` pins their commit and SHA-256 hashes;
upstream licensing and notices are preserved there too.

fmdb's native bridge lives in `adapter/adapter.c`, the Rust mapping and result decoder
in `crates/fmdb-native/src/engine/dryhb_b173.rs`, and Windows compatibility shims in
`../compat.h`. `model.json` documents the integration's capabilities and limits.
The Beta adapter also carries its own `driver-capacity.patch`, and `starting-sequence.patch` adds the push counter, as
the engine has no block-event queue to count from.

See [the shared engine guide](../README.md) for building, testing and upgrading.
