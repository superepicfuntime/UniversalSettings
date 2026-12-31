# Changelog

## Unreleased

The current manifest is `0.0.7`. The repository does not establish whether that
version was published; this section does not claim a release. The `0.0.4`
heading below is retained from the existing changelog; its publication status
is also unverified.

- **Controller coarse adjustment:** use L2/R2 for coarse decreases/increases on all focused numeric
  sliders; holding repeats. It is enabled by default and can be disabled in Universal Settings. The
  bridge polls SDL3/XInput and VISE's GameInput fallback only while enabled and the settings page is
  open, without reading analog sticks.
- **Native price sliders:** PandaMart and ViceGarage prices use native integer sliders, with
  coarse adjustment. Optional currency choices remain available to custom adapters.
- **Scaled price sliders:** dollar prices display in thousands, with the factor visible, while full
  dollar amounts remain in configs. The default ceiling is configurable; PandaMart honors its
  documented `$1,000,000,000` price ceiling.
- **External config changes:** file-backed adapters refresh visible values when their original
  config changes, including while a native page is open.
- **New config settings:** explicit adapters discover unlisted boolean-word switches in their
  original configs; numeric and list settings still need an explicit definition.
- **Universal Settings config:** create `plugins\universal_settings.ini` for its own switches;
  custom adapters can coexist in the same file. Controller coarse adjustment defaults on; the native
  menu and external file edits stay synchronized.
- **New adapters:** Better Exhaust Flames, Subtitles Plus, No Filter, Help Me!, Sorry Officer!, and
  HUD Meters. The Luau adapters edit only original settings assignments; HUD Meters supports both
  documented install layouts.
- **More deployed mods:** add Adrenaline Plus, MakeWay, Trunk Plus, and Zombix Plus with their
  documented controls, ranges, and restart requirements.
- **More adapter updates:** add x3GPS route, minimap, arrow, and turn controls; update Faster
  Startup to 1.2.5 and Subtitles Plus to 1.2.0, including their new settings.
- **Other settings hubs:** support Better Shopping and Better ATMs through their original Mod
  Settings declarations when that hub is absent; suppress matching mods owned by active Mod
  Settings or Leonida MCM hubs instead of showing duplicate pages.
- **Custom adapter folder:** discover `.ini` adapters in `plugins\universal_settings\adapters`
  without recompiling; edits and removals are picked up while running.
- **GPS Arrows:** add source-verified numeric settings and ranges, plus the remaining user-approved
  ranges.
- **Reload performance:** avoid repeatedly scanning all settings for each row when building native
  pages; this keeps larger registrations within VISE's Luau execution budget.

## 0.0.4

- **Native settings:** give each mod without its own VISE Plugins entry a dedicated page in GTA VI's
  native Settings screen. Universal Settings keeps its own entry for its discovery switch; there is
  no combined Mod Settings backup page.
- **Original configs:** read and edit the mod's own files, preserving comments, formatting, and
  unrelated values. Config sections and explicit headings become native subheaders; repeated
  headings and same-named keys in different sections stay distinct.
- **Built-in adapters:** support AnyRack, Fair Races, Faster Startup, Fluid Smoke Dynamics, GPS
  Arrows, GTA6 Custom Radio, Native First Person, Native Quit, PandaMart, Sprint Indoors, That RV
  Life, VI Ammo Capacity, ViceGarage, ViceGarageBoats, and Wear Hat/Mask/Glasses. PandaMart exposes
  selected documented prices; custom ViceGarage free-property lists are preserved.
- **Controls:** add switches, sliders, choices, and Restore Default. Adapters support per-setting
  restart hints, conditional numeric limits, numeric choice ranges, and suffixes such as `%`.
  Generic discovery recognizes `true/false`, `yes/no`, and `on/off`; it does not guess bare `1`/`0`.
- **Pause-menu aliases:** leave known mod-owned entries such as Custom Radio Settings alone rather
  than adding a duplicate. VISE does not provide a public API to move another plugin's root entry.
- **Negative sliders:** preserve small negative float values instead of rounding them to zero.
- **Currency choices:** optional formatted choices keep arbitrary current/default values and nearby
  step choices for custom adapters; built-in PandaMart and ViceGarage prices now use native sliders.
- **Adaptive steps:** numeric settings without an explicit step now use a readable 1/2/5 increment
  based on range and default.
- **Fine slider controls:** selected adapters offer paired coarse and fine native rows that edit the
  same setting; adapter authors can opt in with `fine_step`.
- **Keyboard fine adjustment:** holding Shift on a focused coarse slider temporarily uses its fine
  step when VISE grants keyboard input; releasing Shift restores the coarse step.
- **Dynamic slider ranges:** adapters can derive minimums from other settings, alongside existing
  maximum dependencies; valid ranges update while the native page is open.
- **Config comments:** generic discovery can use adjacent comments for labels, help, and documented
  boolean defaults; quoted scalar values keep their quotes when edited.
- **Large native pages:** aim for 24 rows per tab, with a 64-row safety cap, preserving config
  sections when possible and naming tabs from their headings (for example, General, Shape / Smoke,
  and Advanced). This avoids the native row-maker breakpoint seen on Fluid Smoke Dynamics. Restore
  All resets all tabs of the active mod, not other mods.
- **Adapter diagnostics:** record intended mod versions and log active adapters, version mismatches,
  and unavailable plugin versions in separate summaries without disabling adapters.
- **VISE Menu:** discover extension switches without duplicating a mod's file adapter. Send toggle
  changes directly while paused and preserve registrations through VISE's full Luau reload when a
  script opts in.
- **Reloads:** distinguish documented live file watchers from unverified watchers; support targeted
  native reloads and debounced cooperating-script notifications.
- **Protocol:** add a typed registry, persistence, validation, batching, import/export, reset, and
  change notifications for cooperating mods.
- **Packaging:** add the VISE managed-mod manifest and SHA-256 payload hashes; synchronize native
  plugin metadata from the root manifest. Build and test locally before updating `release`.
- **Contributing:** add an adapter guide with manual steps, an agent prompt, and pull request
  instructions.
