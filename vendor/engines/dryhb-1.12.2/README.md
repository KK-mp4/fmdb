# Dryhb Minecraft 1.12.2 engine

Unmodified C engine sources from [Lean-MineCraft-Model](https://github.com/Dryhb/Lean-MineCraft-Model)
are in `upstream/`. `upstream.lock.json` pins their commit and SHA-256 hashes;
upstream licensing and notices are preserved there too.

fmdb's native bridge lives in `adapter/adapter.c`, the Rust mapping and result decoder
in `crates/fmdb-native/src/engine/dryhb112.rs`, and Windows compatibility shims in
`../compat.h`. `model.json` documents the integration's capabilities and limits.

See [the shared engine guide](../README.md) for building, testing and upgrading.
