# Development

This guide is for contributors and maintainers. It covers setup, builds,
validation, and the boundaries between the native bridge and the Luau registry.
See [AGENTS.md](AGENTS.md) for repository rules, including external deployment.

## Prerequisites

- Windows x64 and PowerShell.
- Visual Studio C++ Build Tools with the x64 C++ toolset and a Windows SDK.
- A VISE 1.2.0 or newer **source tree**, not just the distributed runner.
  The bridge needs both `sdk\include` and `core\include`.
- For the full runtime and end-to-end tests, a built VISE offline test host
  and the released VISE Luau plugin.
- The standalone registry suite uses `luau` on `PATH`, if available.

## Build and validate

Run these from the repository root. Replace the SDK path with your local VISE
source tree.

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include' -TestNative
```

The build compiles `src\native\launcher.cpp`, embeds `src\adapters\*.ini`, copies
the Luau scripts, and writes the payload to `build\payload` before updating
`release`. `release` is updated only after requested tests pass; unchanged
files are not rewritten. `-TestNative` runs the native suite. To build without
tests:

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include'
```

`-SkipNative` is for script-only work; it keeps an existing bridge and does not
compile adapters. Do not use it to validate a new or changed native adapter.
`VISE_SDK_INCLUDE_DIR` can replace `-ViseSdkPath`.

To run the full project build and validation with VISE, first build VISE's
offline test host from its source tree:

```powershell
cmake -S VISE -B C:\vtb -A x64 -DVISE_BUILD_HOSTS=ON -DVISE_BUILD_PLUGINS=ON `
    -DVISE_BUILD_LUAU_PLUGIN=ON -DVISE_BUILD_MENU_PLUGIN=OFF -DBUILD_TESTING=OFF
cmake --build C:\vtb --config Release --target vise_mod_test
```

Then run the project build with the VISE source, build, released Luau plugin,
and runner folder:

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include' -TestNative `
    -ViseSource 'C:\path\to\VISE' -ViseBuild 'C:\vtb' `
    -ViseLuauPlugin 'C:\path\to\vise-luau.asi' `
    -RunnerRoot 'C:\path\to\runner'
```

The runner is read-only. The end-to-end test copies its mod configs into
`build\native\e2e` and changes those copies, not the installed files. Use a
runner with the mods you want covered; absent mods are reported as not installed.
The runtime loads the real script in VISE's released Luau plugin; end-to-end
tests also exercise VISE's native Settings Pages. They do not cover the game's
actual menu drawing, the live VISE Menu, or whether a mod applies a change.
The standalone registry suite is separate:

```powershell
luau tests\registry.spec.luau
```

To check the local package manifest and payload hashes:

```powershell
.\scripts\vmod.ps1 -Payload release -Check
```

The validator checks metadata and SHA-256 hashes. `-SkipNative` keeps an
existing bridge in the manifest when present.

## Continuous integration

GitHub Actions runs on pushes to `main`, pull requests, and manual dispatch.
The Windows job checks out VISE 1.2.2 at a pinned commit, builds its offline
host and Luau plugin, and builds the matching standalone Luau CLI. It runs the
standalone registry tests, native tests, Luau runtime tests, and end-to-end
tests against an empty runner fixture. The end-to-end suite creates its own
synthetic mods; no game or deployed mod directory is required.

The job validates the packaged manifest and hashes, then uploads `release/`
as a seven-day `UniversalSettings` artifact. It does not deploy or publish a
GitHub release.

## Architecture

| Area | Responsibility |
| --- | --- |
| `src\native\launcher.cpp` | Plugin lifecycle, pause entries, adapter discovery, file saves, VISE Menu pipe, and reloads. |
| `src\native\ini_adapter.hpp` | Adapter manifest parsing, config reads/writes, generic discovery, and registration payloads. |
| `src\native\settings_page.hpp` | Native GTA VI page, tab and row layout, slider synchronization, and change polling. |
| `src\native\controller.hpp` | Trigger polling and repeat handling for controller coarse adjustment. |
| `src\native\own_config.hpp` | Universal Settings' own config and its generated example. |
| `src\native\vise_menu_pipe.hpp` | VISE Menu's local control pipe and event handling. |
| `src\native\json.hpp` | Lightweight JSON parsing and serialization for native event payloads. |
| `src\adapters` | Built-in adapter manifests, embedded during the native build. |
| `src\scripts\universal_settings.luau` | Event entry points and coordination between the registry, native bridge, and VISE Menu. |
| `src\scripts\lib` | Registry, batching, storage, native provider fallback, and VISE Menu helpers. |
| `tests` | Native C++ tests, standalone Luau registry tests, VISE runtime tests, and end-to-end tests. |
| `scripts` | PowerShell build and manifest/hash validation utilities. |

The C++ bridge is in `src\native`; `scripts` holds the PowerShell utilities.
The `build` and `release` directories are generated output, not source.

The Luau registry owns cooperating-mod values and persistence; file-backed
adapters use the original mod's config as the source of truth. The native
bridge handles writes while the game is paused. The older
`vise-mod-settings.asi` provider is a fallback for switches only, not a
replacement for VISE's native Settings Pages.

See the [adapter guide](docs/ADAPTERS.md) for manifest fields and the
[event protocol](docs/PROTOCOL.md) for cooperating mods.

## Integration principles

- Follow GTA VI's native settings UI and behavior; review compatibility with
  new GTA VI and VISE versions rather than assuming existing hooks still work.
- Keep VISE hook initialization and cleanup paired; avoid conflicts with other
  mods' pause entries and preserve their original binaries and config files.
- Keep native shared state synchronized and surface settings errors explicitly.
  Validate and enforce constraints before persisting or publishing changes.
- Mod Settings and Leonida MCM can own overlapping mod pages. Universal
  Settings detects active hubs and skips only the mods they handle; Mod
  Settings declarations are also a fallback for mods such as Better Shopping
  and Better ATMs when that hub is absent. See the
  [protocol compatibility notes](docs/PROTOCOL.md#other-settings-hubs).

## Code conventions

- C++ uses `snake_case` functions and variables and `PascalCase` types.
  Keep native headers in `src\native` and adjacent to the code they support.
- Luau uses `camelCase` functions and variables and `PascalCase` exported
  types; keep existing `--!strict` modules strict.
- Adapter filenames use lowercase with underscores, and a mod's public ID
  should remain stable. Preserve public event names; they are integration
  contracts. Follow neighboring files before introducing a new pattern.

## Release and safety

The root [vmod.json](vmod.json) is the version and metadata source of truth.
The native plugin and packaged manifest use it. The local `release` folder
contains:

- `plugins\universal_settings_bridge.asi`: native Settings Pages, adapters,
  config-file handling, and VISE Menu discovery.
- `scripts`: the Luau registry and event protocol. Both the bridge and scripts
  are needed.
- `vmod.json`: packaged metadata and SHA-256 hashes for the plugin and scripts.

Builds are local only. Deployment is handled externally; do not copy output
to a game or runner. See [AGENTS.md](AGENTS.md#deployment) for the repository
rule. After an external update, restart the game and open
**Pause > VISE Plugins**.

The bridge keeps the fixed filename `universal_settings_bridge.asi`; its
version is in the manifest and native plugin metadata. The current manifest
validator accepts two to four numeric components, not SemVer prerelease
suffixes such as `-rc.1`. Keep that tooling constraint in mind when planning
a prerelease; do not silently change the VISE manifest format.
