# Universal Settings

Universal Settings puts the settings of installed GTA VI mods inside
**Pause > VISE Plugins**. It is for players who want native controls and mod
authors who want to expose settings without replacing original files.

[Requirements](#requirements) · [Getting started](#getting-started) ·
[Documentation](#documentation)

## Project goals

Provide a unified, extensible interface for configuring mod settings with
GTA VI's native controls and a consistent keyboard and controller experience.
The goal is to integrate settings from any mod, regardless of how it exposes
them; actual support depends on whether a config, VISE Menu integration, or
the event protocol is available. Settings should be easy to add or remove,
support appropriate data types and constraints, persist when applicable, and
notify cooperating mods when values change.

## Getting started

1. Install VISE 1.2.0 or newer with its Luau plugin.
2. Put the contents of the release payload into the runner folder that
   contains VISE, keeping `plugins` and `scripts` in their respective folders.
3. Start GTA VI, open **Pause > VISE Plugins**, and choose a mod.

Deployment for this repository is handled externally; see
[Development](DEVELOPMENT.md#release-and-safety) for local build and output details.

## How it works

Each mod that does not already have a VISE Plugins entry gets its own entry and
native page; there is no combined backup page. Universal Settings also has its own
entry for its own switches. Switches, sliders and choices are the game's own
controls, including Restore Default. No overlay, and no patched binaries.
Selected sliders also have a paired **(fine)** row for smaller adjustments; both
rows edit the same setting and stay synchronized. VISE 1.2 may show paired whole-number
sliders with decimal formatting so the coarse row can display off-step values.
When VISE grants keyboard input, holding Shift on a focused coarse row temporarily
uses its fine step; releasing Shift restores the coarse step.
Controller L2/R2 coarse adjustment is enabled by default; disable
**Controller L2/R2 coarse adjustment** in Universal Settings if desired.
L2 decreases and R2 increases a focused slider by its coarse step; holding
repeats. It works on all numeric sliders, defaulting to ten regular steps
capped at the slider range. It polls the runner's
SDL3/XInput controller only while enabled and the settings page is open, with
VISE's GameInput fallback when neither is connected. Light trigger presses are
detected at 20%, with a 10% release threshold. Analog sticks are unchanged;
the paired **(fine)** row remains available where configured.

Universal Settings creates `plugins\universal_settings.ini` on first run.
Native changes update it, and external edits are reread while the game is
running. See [local adapter and settings configuration](docs/ADAPTERS.md#local-adapters-and-settings)
for the defaults and legacy migration behavior.

## Where settings come from

| Source | How |
|---|---|
| Mods with a config file | Read from and written to the file the original mod uses |
| VISE Menu extensions | Through VISE Menu's local, current-user-only control pipe |
| Mods that register | Through the [event protocol](docs/PROTOCOL.md) |

Built-in config file support: Adrenaline Plus, AnyRack, Better Exhaust Flames,
Fair Races, Faster Startup, Fluid Smoke Dynamics, GPS Arrows, GTA6 Custom Radio,
MakeWay, Native First Person, Native Quit, PandaMart, Sprint Indoors & Hotel
Fast Travel, Subtitles Plus, That RV Life, Trunk Plus, VI Ammo Capacity,
ViceGarage, ViceGarageBoats, Wear Hat, Mask & Glasses Together, x3GPS, and
Zombix Plus. x3GPS includes route, minimap, arrow, and turn settings.
Also supported: No Filter, Help Me! and Sorry Officer!; these edit only their
original Luau `SETTINGS` assignments and leave the rest of each script untouched.
HUD Meters is supported in both its ViceHook and VISE install layouts.
Better Shopping and Better ATMs use their original Mod Settings registrations;
Universal Settings provides their controls when that hub is absent. If Mod
Settings or Leonida MCM is active and handles a mod, Universal Settings leaves
that mod to it instead of showing a duplicate page.
Only installed mods are shown. VISE itself is excluded: it already has its own
menu in VISE Plugins. An individual mod's VISE Plugins entry opens a page with
only that mod's settings. VISE has no entry-list API, so exact name and `Name Settings`
matches are preserved; an existing entry with another unrelated name cannot be detected.
If VISE Plugins is full, additional mods cannot get their own entry.
Known mod-owned Pause Menu labels can be declared as `pause_entry` aliases.
Universal Settings leaves them alone rather than adding a duplicate; VISE does not
expose a way to move another plugin's root entry into VISE Plugins.
Active adapters are listed once in the log. When a plugin exposes a Windows
file-version resource, Universal Settings warns if it differs from the adapter's
intended version, without disabling it. Plugins without a version resource are
listed separately in one warning.
PandaMart exposes selected documented prices and the drawn-home floor switch; its
large per-vehicle and furniture price lists remain in its original config. ViceGarage
and ViceGarageBoats expose None/All for free properties; custom property lists are
preserved and must be edited in their original files.
PandaMart and ViceGarage property prices use native sliders displayed in
thousands (for example, `2.5` means `$2,500`). The original config still stores
the full number. The default dollar ceiling is `2000000`; raise `max_dollars`
in Universal Settings when a mod supports higher prices. Current/default values
above that ceiling remain visible. PandaMart has a documented
`1000000000` price ceiling, which its adapter honors independently of the
global default.

For any other mod, settings spelled `true/false`, `yes/no` or `on/off` are found
automatically if the config file has the same name as the plugin beside it.
A plain `1` or `0` is not guessed, because it may be an amount.
Explicit adapters also discover newly added boolean-word settings in their
original config; numeric and list settings still need an adapter.

A file is written as soon as a setting is changed, and only that value changes:
comments, order and spelling stay. A mod manager's own copy is never changed,
so reinstalling a mod there may bring back its original settings. Sections
marked **(restart to apply)** belong to mods that read their file only at start.
File-backed adapters reread external config edits while the game is running and
refresh visible values when the native page is open. Changes made only in a
mod's own in-memory menu cannot be observed unless it writes its config. An
external value outside an adapter's supported range is not shown or overwritten.

GPS Arrows and Fluid Smoke Dynamics reread their files live. VISE Menu toggles
are sent directly to VISE while the game is paused. Other mods may still need a
restart, or a reload where their documentation says so; unknown config watchers
are marked as unverified rather than assumed to work live. Sprint Indoors
supports ViceHook reload (Insert); Custom Radio and Fair Races do not reread
direct config edits live.

When a mod explicitly opts in, Universal Settings can request a targeted native
plugin reload after a short debounce; it never reloads all plugins. Cooperating
Luau scripts can subscribe to `universal_settings:reload` (or provide their own
`reload_event`) to reread configuration themselves. VISE 1.2 has no targeted
Luau VM reload export. A config beside its matching Luau script, or a mod with
`reload_scripts=1`, opts into VISE's full script reload. Universal Settings
preserves its own registrations through that reload; other mod authors own their
reload handling. Reloading does not edit script files; script-backed adapters
edit only their original settings assignments.

## Limits

- Text settings, and numbers without a known range, are not shown.
- A value the page could not show correctly (such as `default` where a number is
  expected) is left alone and not shown.
- Negative native sliders retain their numeric values, but VISE 1.2's stock
  float widget can clamp the thumb at zero. Correcting that display requires
  a VISE-side fix; Universal Settings does not replace the sliders with choices.
- One mod can use up to eight tabs. Universal Settings aims for 24 rows per tab
  and caps each at 64 for native stability; VISE allows 128 per tab and
  512 rows globally. Sections stay together when possible; tab names use their
  config headings and identify continuations. Restore All resets every tab of
  the active mod, not other mods; Restore Default resets the focused row.
- Numeric sliders can use another setting as a live minimum or maximum when
  the adapter declares that dependency. Values outside the resulting range are
  not shown or overwritten.
- Mods without a config file learn about a change when you resume, because VISE
  scripts pause with the game.
- **Discover VISE Menu switches** turns on VISE Menu's Local Control Pipe.
  Turning the switch off stops discovery; the pipe itself is turned off in
  **VISE Menu > Settings > Key Bindings**.

## Adding a mod

Add an official adapter under `src/adapters`, or use a local-only adapter
without recompiling. The [adapter guide](docs/ADAPTERS.md) covers fields,
examples, and local configuration. Mod authors can instead integrate through
the [event protocol](docs/PROTOCOL.md).

## Requirements

- [VISE](https://github.com/letilav0/VISE) 1.2.0 or newer, with its Luau plugin
- On an older VISE, `vise-mod-settings.asi` (from vise-apps 0.2.0) can show the
  switches in a tab under Pause > Settings instead. It has no sliders or choices.

## Documentation

- [Development](DEVELOPMENT.md): setup, architecture, validation, and local output.
- [Adapter guide](docs/ADAPTERS.md): add or customize a file-backed mod.
- [Event protocol](docs/PROTOCOL.md): integrate a cooperating mod.
- [Changelog](CHANGELOG.md): notable changes and release status.
- [Roadmap](TODO.md): open work and known limitations.

## License

No license file is present in this checkout. Do not infer reuse permissions
from the availability of the source.
