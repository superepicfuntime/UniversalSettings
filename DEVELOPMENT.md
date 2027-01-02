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
  and the VISE Luau plugin, plus CMake and the offline core/compat libraries.
- The standalone registry suite needs `luau` on `PATH` or an explicit CLI path.

## Build and validate

Run these from the repository root. Replace the SDK path with your local VISE
source tree.

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include' -TestNative
```

The build compiles `src\native\launcher.cpp`, embeds `src\adapters\*.ini` and
the documented config template, copies the Luau scripts and default config,
and writes `build\payload` before updating `release`. `release` is updated
only after requested tests pass; unchanged files are not rewritten.
`-TestNative` runs the native suite. To build without tests:

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include'
```

`-SkipNative` is for script-only work; it keeps an existing bridge and does not
compile adapters. Do not use it to validate a new or changed native adapter.
`VISE_SDK_INCLUDE_DIR` can replace `-ViseSdkPath`.

To run the full project build and validation with VISE, first build VISE's
offline test host from its source tree:

```powershell
cmake -S VISE -B C:\vtb -A x64 -DVISE_BUILD_HOSTS=ON -DVISE_BUILD_PLUGINS=OFF `
    -DVISE_BUILD_LUAU_PLUGIN=ON -DVISE_BUILD_MENU_PLUGIN=OFF `
    -DVISE_ENABLE_IMGUI_OVERLAY=OFF -DBUILD_TESTING=OFF
cmake --build C:\vtb --config Release --target vise_mod_test vise_luau_plugin vise_offline_core vise_compat_common
```

Then run the project build with the VISE source and build folders, the Luau
plugin built above, and a runner folder (an empty fixture is sufficient):

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include' -TestNative `
    -ViseSource 'C:\path\to\VISE' -ViseBuild 'C:\vtb' `
    -ViseLuauPlugin 'C:\vtb\plugins\luau\Release\vise-luau.asi' `
    -RunnerRoot 'C:\path\to\runner'
```

The end-to-end suite requires `-ViseSource`, `-ViseBuild`, `-ViseLuauPlugin`,
and `-RunnerRoot` together; `-ViseBuild` also runs the Luau runtime tests.
The runner is read-only: end-to-end tests copy its mod configs into
`build\native\e2e` and edit only those copies. Use a runner with mods you want
covered; absent mods are reported, and an empty runner fixture is supported.
The runtime tests load the real script in VISE's Luau plugin; end-to-end
tests also exercise VISE's native Settings Pages. They do not cover the
game's actual menu drawing, the live VISE Menu, or whether a mod applies a
change. The standalone registry suite is separate:

```powershell
luau tests\registry.spec.luau
```

To check the local package manifest and payload hashes:

```powershell
.\scripts\vmod.ps1 -Payload release -Check
```

The validator checks metadata and SHA-256 hashes for all packaged files,
including the shipped config and license. `-SkipNative` keeps an existing
bridge in the manifest when present; it does not compile native changes.

## Continuous integration

GitHub Actions runs on pushes to `main`, pull requests, and manual dispatch.
The Windows job checks out VISE 1.2.2 at a pinned commit, builds its offline
host and Luau plugin, and builds the matching standalone Luau CLI. It runs the
standalone registry tests, native tests, Luau runtime tests, and end-to-end
tests against an empty runner fixture. The end-to-end suite creates its own
synthetic mods; no game or deployed mod directory is required.

The job validates the packaged manifest and hashes, then uploads `release/`
as a seven-day `UniversalSettings` artifact. It does not deploy or publish a
GitHub release. See [the workflow](.github/workflows/ci.yml) for exact flags.

## Architecture

| Area | Responsibility |
| --- | --- |
| `src\native\launcher.cpp` | Plugin lifecycle, pause entries, adapter discovery, file saves, VISE Menu pipe, and reloads. |
| `src\native\ini_adapter.hpp` | Adapter manifest parsing, config reads/writes, generic discovery, and registration payloads. |
| `src\native\settings_page.hpp` | Native GTA VI page, tab and row layout, slider synchronization, and change polling. |
| `src\native\controller.hpp` | Controller trigger polling and repeat handling. |
| `src\native\file_watch.hpp` | Windows directory notifications and retry for watched INI paths. |
| `src\native\own_config.hpp` | Universal Settings' own config, embedded documentation, and generated example. |
| `src\native\vise_menu_pipe.hpp` | VISE Menu's local control pipe and event handling. |
| `src\native\json.hpp` | Lightweight JSON event-payload reader. |
| `src\adapters` | Built-in adapter manifests, embedded during the native build. |
| `src\config\UniversalSettings.ini` | Documented default config copied to the release and embedded for first-run generation and upgrades to older configs. |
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

INI change detection uses directory notifications and a two-second fallback.
Watched file directories are reconciled when adapters change; missing paths
fall back to an existing ancestor and are retried. Notifications compare file
contents when timestamps have not changed, so atomic replacements remain
observable while the settings page is paused. Config text is parsed once per
publication, then reused for supplemental discovery and row lookup.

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

- `plugins\UniversalSettings.asi`: native Settings Pages, adapters,
  config-file handling, and VISE Menu discovery.
- `plugins\UniversalSettings.ini`: default config, included in the release.
- `scripts`: the Luau entry, modules, and event protocol. Both the bridge and
  scripts are needed.
- `vmod.json`: packaged metadata and SHA-256 hashes for all payload files.
- `LICENSE`: the GNU General Public License v3.0 only, included with each payload.

Builds are local only. Deployment is handled externally; do not copy output
to a game or runner. See [AGENTS.md](AGENTS.md#deployment) for the repository
rule. After an external update, restart the game and open
**Pause > VISE Plugins**.

The bridge keeps the fixed filename `UniversalSettings.asi`; its
version is in the manifest and native plugin metadata. The current manifest
validator accepts two to four numeric components, not SemVer prerelease
suffixes such as `-rc.1`. Keep that tooling constraint in mind when planning
a prerelease; do not silently change the VISE manifest format.

To prepare a GitHub release asset after validation, archive the contents of
`release` (not the enclosing folder), so `vmod.json` is at the archive root:

```powershell
$payload = @(Get-ChildItem -LiteralPath release | ForEach-Object { $_.FullName })
Compress-Archive -LiteralPath $payload -DestinationPath build\UniversalSettings-1.2.0.zip -Force
```
