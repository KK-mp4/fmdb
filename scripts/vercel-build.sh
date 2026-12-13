#!/usr/bin/env bash
set -euo pipefail

export PATH="${CARGO_HOME:-$HOME/.cargo}/bin:$PATH"
if ! command -v rustup >/dev/null; then
  curl --proto '=https' --tlsv1.2 -fsSL https://sh.rustup.rs | sh -s -- -y --no-modify-path --default-toolchain none
fi

# Cargo selects the toolchain and WASM target from rust-toolchain.toml.
if [[ "$(wasm-pack --version 2>/dev/null || true)" != 'wasm-pack 0.13.1' ]]; then
  cargo install wasm-pack --version 0.13.1 --locked
fi

npx --yes pnpm@11.20.0 assets
npx --yes pnpm@11.20.0 build
