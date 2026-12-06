# launcher/

**CTR Launcher**, the player's front end: drop your disc, press Play, and the game is compiled from source and
started. A Tauri app: the window is TypeScript built with Bun (`src/`, `index.html`), the work is Rust
(`src-tauri/src/`: the disc check, settings, the build, updates, crash reports).

```
bun install
bun run app      # run it from this checkout
bun run build    # the exe; tools/launcher/package_windows.py makes the full player package
bun test         # the window's tests; `cargo test` in src-tauri/ for the Rust side
```

Everything else: [docs/LAUNCHER.md](../docs/LAUNCHER.md).
