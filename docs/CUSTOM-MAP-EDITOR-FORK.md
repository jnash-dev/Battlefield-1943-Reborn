# Custom-map editor fork (interim)

This is `jnash-dev/Battlefield-1943-Reborn`, a fork of TekRantGaming/Battlefield-1943-Reborn
whose default branch (`custom-map-editor`) carries the changes needed by the standalone
BF1943 Map Editor and by the custom Midway map's feathered sand coastline.

It exists as an interim distribution for individual server owners until upstream solves
data-driven custom terrain surfaces on its own. Gameplay, matchmaking and netcode are
unchanged from upstream — this fork only adds custom-map/level build support and one
renderer pass. A dedicated server is the *same* `bf1943.exe` run with `--server`.

## Base

Upstream `in-dev-sdk-v12` tip `3ff80bc1`, plus:

- `custom_maps.cpp`, `level_variants.cpp`, `terrain_shape.cpp` — custom `.bfmap` build support
  and the map editor's terrain painting/shaping reached from the level build.
- `ctf_pose.cpp`, `level_variants.cpp` — build fixes for the sdk-v12 tree.
- `coast_sand.cpp/.h`, `renderer.cpp`, native-x-renderer `CMakeLists.txt` — a renderer pass
  that lays an editor-generated sand mesh over the terrain at the AO moment, independent
  of the level's mask footprint. This is the only way found so far to get a genuinely
  feathered beach on new land; every terrain-cache-only route (mix slots, mask atlas,
  MaterialMap, baked decals) is gated to Wake's original footprint or crashes level load.

## Build

Windows (clang + Ninja):

```sh
cd bf
cmake --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-relwithdebinfo
```

The game/server binary is `bf/out/build/win-amd64-relwithdebinfo/bf1943.exe` (the exact folder
name follows the configure preset). Linux uses `linux-amd64-relwithdebinfo`; its launcher
also provides `bf1943-server`.

To verify what you built:

```sh
bf1943.exe --version
```

## Dedicated server / netcode

Start the server exactly as upstream:

```sh
bf1943.exe --server --cl=-dedicated
```

or through the upstream server package (`server/gmhost.py`, `manager.py`). The fork does not
touch Frostbite's networking, the backend, or the server's match rules — a client and a
server built from this branch talk to each other and to upstream servers unchanged. In our
dev runs the server log said `the server list said Midway`, with both client and server
hooked, and joins/combat proceeded normally.

## Editor

The map editor lives in a separate repo:
<https://github.com/jnash-dev/BF1943_Map_Editor> (branch `feature/topo-overlay`).

- Point the editor's **BF1943 exe** field at this fork's `bf1943.exe`.
- Point **Reborn root** at a checkout whose `game`, `user`, `custom_maps`, `maps`, `fonts`
  and `data/coast_sand` folders the editor can write.
- Use **Build/sync to BF1943 Reborn custom map and launch via runtime hook**. The editor's
  `bf1943_runtime_map_hook.py` patches the level-name string in memory only
  (`Levels/Wake_island_s` → `Levels/custom_midr`); it never replaces a vanilla on-disk slot.

The editor writes `mesh.bin` and `sand.bin` (generated from the map's heightmap) into
`data/coast_sand` beside the executable. The renderer pass is **on by default**; if those
files are missing it logs one warning and the stock beach renders. Set `NXR_COAST_SAND=0`
to force the pass off (useful for A/B comparison).

## Distribution notes for server owners

- Ship this `bf1943.exe` together with the editor-generated `data/coast_sand` files for the
  map you host. Clients need the same executable to see the coastline; a server without a
  GPU runs the identical binary in `--server` mode and needs no coast data.
- Keep the three terrain caches byte-identical where the editor writes them (client cache,
  private-match server cache, `game/dist/xenon/levels/<map>`).
- `data/coast_sand` is currently one global folder, i.e. one baked coastline per build. A
  host serving several custom maps needs a separate build/data set per map until the pass
  is made level-keyed.

## Why not map-only?

Stock recomp cannot render this coastline from a `.bfmap` or level cache alone. The shader
list (`bf/data/shaders/bf1943-shaders.list`) can only reproduce the microcode the renderer
already expects: every XOR patch is hash-verified, and the renderer keys programs on the hash
of the guest microcode (`state.cpp:811`), so a patched shader is never used unless the guest
microcode on disk changes too. Adding decal records to `Visual.res` crashes level load with
a 1.85 GB allocation. Upstream's own "Wake Island sand drawing" is likewise compiled C++
keyed on the level folder. A data-driven ground-decal API upstream is the clean long-term fix.
