# B3B

Convert **Black Ops III** Zombies maps into **Black Ops II** Zombies mods for Plutonium T6.

B3B is an early work in progress. Its first map is **Shadows of Evil** (`zm_zod`), and there is no release or desktop app for it yet: builds run from the command line.

## Where it stands

| Part | Status |
| --- | --- |
| Spawning into the map in BO2 | Works |
| World geometry and collision | Converted |
| Textures | Colour and normal maps converted; gloss, reveal and detail maps are not |
| Materials | Drawn with BO2 stand-in techniques chosen by each BO3 material's role (opaque, alpha test, blend) |
| Static models | All 2,404 models and 63,653 placements read; the smallest static-only ones are dropped to fit T6's 2,800 model limit, each one reported |
| Lighting, sun and light grid | Not converted yet |
| Brush models | Not read yet |
| Zombie path nodes | Not converted yet, so zombies cannot path |

Every build writes reports listing what was converted, what was approximated, and what is missing.

## How it works

BO3's fastfiles are not read directly. B3B reads the map from a running copy of Black Ops III instead:

```mermaid
flowchart LR
    A["BO3 with the map loaded"] --> B["t7-dump"]
    B --> C["stage-bridge"]
    C --> D["build-mod, compile-scripts, bridge-link"]
    D --> E["package"]
    E --> F["BO2 Zombies mod"]
```

1. **`waw2bo2n t7-dump <folder>`** attaches to `BlackOps3.exe` or `boiii.exe` with a map loaded. It reads the render and collision worlds, the entities, the materials and the placed models from the game's memory, plus the texture and mesh data streamed from BO3's `.xpak` files.
2. **`stage-bridge`** turns that dump into a BO2 map project: world, materials, images, models and scripts.
3. **`build-mod`**, **`compile-scripts`** and **`bridge-link`** build `mod.ff` and the map zone with the T6 linker.
4. **`package`** installs the mod into Plutonium's `mods` folder.

`waw2bo2n` without arguments lists every command and its arguments.

## Requirements

- Black Ops III on PC, to load the map that gets dumped
- Black Ops II with the BO2 Mod Tools
- Plutonium T6
- Windows, Visual Studio Build Tools and CMake to build the converter (see [Development](docs/DEVELOPMENT.md))

## Background

B3B is the third of three converters that share the same engine:

- [B2W](https://github.com/Ticass/B2W): World at War to Black Ops II
- B2B: Black Ops to Black Ops II
- B3B: Black Ops III to Black Ops II

Much of this repository's documentation still describes B2W, which B3B grew from.

## Licence

GPL-3.0, the licence of [OpenAssetTools](https://github.com/Laupetin/OpenAssetTools), which the converter is built on. Bundled third-party code keeps its own licence (see `native/licenses` and `vendor`).
