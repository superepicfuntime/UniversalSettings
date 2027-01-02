# Universal Settings

Universal Settings puts supported GTA VI mod settings under
**Pause > VISE Plugins**. It uses GTA VI's native controls and edits each mod's
original config; it does not patch mod binaries or use an overlay.

[Getting started](#getting-started) · [Requirements](#requirements) ·
[Documentation](#documentation)

The goal is to expose settings from as many mods as possible without replacing
their files: through original configs, VISE Menu integration, or the event
protocol. Support depends on what each mod exposes.

## Getting started

1. Install VISE 1.2.0 or newer with its Luau plugin. Download
   [Universal Settings from GitHub Releases](https://github.com/superepicfuntime/UniversalSettings/releases/latest).
2. Put the release payload into the runner folder that contains VISE. Keep
   `plugins` and `scripts` in their respective folders.
3. Start GTA VI, open **Pause > VISE Plugins**, and choose a mod.

If upgrading from `universal_settings_bridge.asi`, remove the old file before
installing `UniversalSettings.asi`. The release includes
`plugins/UniversalSettings.ini`; Universal Settings also creates it on first
run if absent. Native menu changes update it, and external edits are reread
while the game runs. See [local configuration](docs/ADAPTERS.md#local-adapters-and-settings)
for defaults and migration from older filenames.

Deployment is handled externally. [Development](DEVELOPMENT.md#release-and-safety)
describes local build output and safety rules.

## How it works

Each supported mod gets an individual page and entry when it does not already
have one; there is no combined backup page. Universal Settings has its own
entry for its options. Entries it adds for other mods end in **[US]** (for
example, `PandaMart [US]`); this means **Universal Settings**. Mod-owned
entries keep their original names. Native controls include switches, sliders, choices,
Restore Default, and Restore All. The latter resets all tabs of the active mod,
not other mods. Cooperating mods can also expose an
[Open Mod Menu action](docs/PROTOCOL.md#register-a-mod).

Only installed mods are shown. VISE itself is excluded. Existing exact `Name`
and `Name Settings` entries and declared pause-entry aliases are preserved.
VISE does not expose an entry list or let Universal Settings move another
plugin's root entry; unrelated existing names cannot be detected reliably.
If VISE Plugins is full, additional entries cannot be added.

### Slider controls

- Sliders with an explicit fine step have a paired **(fine)** row. Both rows
  edit the same setting and stay synchronized. VISE 1.2 may display paired
  whole-number sliders with decimal formatting.
- Holding **Shift** on a focused coarse slider temporarily uses its fine step
  when VISE grants keyboard input; releasing Shift restores the regular step.
  The focused row's D-pad help follows this change when VISE supports live help.
- **L2/R2 coarse adjustment** is on by default. L2 decreases and R2 increases
  by the configured coarse step; holding repeats. Automatic steps balance ten
  regular steps against 20% of the range, with a minimum of 5%; small ranges
  can use two regular steps. It polls SDL3/XInput while the page is open,
  with VISE's GameInput fallback when neither is connected. Analog sticks
  are unchanged.
- Bottom help shows the D-pad Left/Right step for numeric sliders, followed by
  L2/R2 and their coarse step when enabled. These are native row-help prompts,
  not additions to VISE's stock footer. Different points use `~n~`; a blank
  line separates controller prompts from the description or other details.
  Scaled settings also show their calculated current value. Live help updates
  require VISE to expose `settings_page_row_set_help`.

### Where settings come from

| Source | Behavior |
| --- | --- |
| Mod config files | Read from and written to the original config, preserving comments, order, and spelling where possible. |
| VISE Menu extensions | Discover switches through VISE Menu's current-user-only Local Control Pipe. Sliders and choices are not editable through that pipe. |
| Cooperating mods | Register through the [event protocol](docs/PROTOCOL.md). |

VISE Menu discovery is enabled by default. Turning it off stops discovery;
turn off the pipe itself in **VISE Menu > Settings > Key Bindings**.

### Automatic discovery

Generic discovery looks for a config beside a matching plugin or same-name
Luau script. It also checks matching configs inside VISE package folders.

| Mode | What is inferred |
| --- | --- |
| `safe` | Boolean words: `true/false`, `yes/no`, `on/off`. |
| `default` | Safe detection plus `1`/`0` when adjacent comments identify both states, including inverted mappings. |
| `aggressive` | Default detection plus `1`/`0` on boolean-looking keys and numeric sliders when comments document a range or a percent value is present. Opt-in. |

Explicit adapter settings always win. Explicit adapters can discover unlisted
boolean-word settings; numeric and list settings still need definitions.
An adapter can opt out with `discover=0`.

### File edits and reloads

File-backed settings are written immediately and refresh when their original
config changes externally. Windows file notifications detect edits and atomic
replacements promptly; a two-second scan remains as a fallback. This also
works while the native page is paused. Changes made only in a mod's in-memory
menu cannot be observed unless it writes its config. Values outside an
adapter's supported range are not shown or overwritten. A mod manager's own copy is not changed,
so reinstalling through that manager may restore its original settings.

Settings marked **(restart to apply)** belong to mods that read their config
only at startup. GPS Arrows, Fluid Smoke Dynamics, and Subtitles Plus reread
their files live. Sprint Indoors supports ViceHook reload (Insert). Custom
Radio and Fair Races generally require a restart; Custom Radio's radio-wheel
visibility has a separate live exception. Native help only notes when a restart
is required; it does not announce live, manual-reload, or unverified behavior.

Cooperating scripts can subscribe to `universal_settings:reload` or declare a
custom reload event. Native plugin reloads require an explicit opt-in.
`reload_scripts=1` requests VISE's full Luau reload, not a targeted reload;
other mod authors own their reload handling. Script-backed adapters edit only
the original settings assignments, not the rest of the script.

## Built-in support

The following mods have file-backed adapters. Only installed mods are shown.

| Mods | Mods |
| --- | --- |
| Adrenaline Plus | No Filter |
| AnyRack | PandaMart |
| Better Exhaust Flames | Side Mission Markers |
| Better Partner | Sorry Officer! |
| Fair Races | Special Weapons Buyable |
| Faster Startup | Sprint Indoors & Hotel Fast Travel |
| Fluid Smoke Dynamics | SteamControllerPlus |
| GPS Arrows | Subtitles Plus |
| GTA6 Custom Radio | That RV Life |
| Help Me! | Trunk Plus |
| Honest Races | Under Cover Carry |
| HUD Meters | VI Ammo Capacity |
| Immersive Clothing | ViceGarage |
| Lively NPCs | ViceGarageBoats |
| MakeWay | VISE Realistic Guns: Armor Pierce |
| Native First Person | VISE Realistic Guns: Caliber |
| Native Quit | VISE Realistic Guns: Gun Stats |
| VISE Realistic Guns: Headshot Lethal | VISE Realistic Guns: Lethal |
| ViseTweaks | Wear Hat, Mask & Glasses Together |
| x3GPS | x3Inferno |
| Zombix Plus | |

- **Better Shopping** and **Better ATMs** use their original Mod Settings
  registrations. Universal Settings provides controls when that hub is absent.
  Active Mod Settings or Leonida MCM ownership suppresses matching duplicate
  pages.
- **PandaMart 9.0.2** exposes feature switches (restart required), home-life
  settings, selected property, yacht and cruise prices, and business-retention
  settings. Price changes are read live by PandaMart. Its large vehicle,
  furniture and dealer catalogs stay in the original config and are not
  auto-discovered in aggressive mode.
- **ViceGarage** and **ViceGarageBoats** expose None/All for free properties;
  custom lists remain in their original files.
- **PandaMart**, **ViceGarage**, and **ViceGarageBoats** prices display in
  thousands (for example, `2.5` is `$2,500`). The default ceiling is
  `2000000`; `max_dollars` can raise it. Current/default prices above the
  ceiling remain visible. PandaMart independently honors its documented
  `1000000000` ceiling. Help shows exact dollar amounts.
- **Sprint Indoors** exposes common keyboard/controller bindings and retains
  unlisted current combinations. Missing binding keys show
  **Missing (restore default)**. Restore Default/All can add them without
  changing unrelated config. Explicit unbound/blocked tokens are supported
  only when documented; there is no key capture or global input interception.
- **SteamControllerPlus** exposes haptic gain, crash boost and thresholds,
  plus all four paddle bindings. It watches its original config live.
- **Better Partner** exposes prompts, diagnostics and wheel artwork settings;
  **Lively NPCs** exposes density, behavior and combat choices. Both adapters
  watch their original configs live. **ViseTweaks** exposes startup and
  diagnostic switches that require a restart.
- **No Witnesses** provides its own settings registration, including the
  officer sight slider, and watches its INI live; generic duplicate switches
  are suppressed.
- **x3GPS** exposes route, minimap, arrow, and turn controls. Its config
  beside the installed DLL takes precedence over a duplicate in `plugins`.
- **Honest Races** exposes opponent speed and game speed changes; **x3Inferno**
  exposes aircraft wreck fire and smoke and watches its config live.
- **Immersive Clothing** watches its original config live; processor threads
  require a restart. **Under Cover Carry** exposes concealment, size rules,
  trunk recall and controls from its personal config.
- **Special Weapons Buyable** exposes selected shop switches and prices;
  **Side Mission Markers** exposes its master switch and marker style.
- **VISE Realistic Guns** covers Caliber, Gun Stats, Lethal, Armor Pierce
  (now Realistic Vests), and Headshot Lethal (now Realistic Wounds). Gun Stats
  leaves unlisted gun entries and `stock` values alone.
- **HUD Meters** supports ViceHook and VISE layouts. **No Filter**, **Help
  Me!**, and **Sorry Officer!** edit only their original Luau `SETTINGS`
  assignments.

## Limits

- Text settings and numbers without a known range are not shown. Unsupported
  values (for example `default` where a number is expected) are left alone.
- VISE 1.2's stock float sliders can clamp negative thumbs at zero; numeric
  values are preserved. A VISE-side fix is required.
- VISE has no native text entry or numeric formatting; large integers can show
  scientific notation. It limits native settings to 512 rows globally and eight
  tabs per mod. Universal Settings targets 24 rows per tab and caps each at 64
  for stability. Sections stay together when possible. VISE caps help at 255
  bytes; long descriptions are shortened to preserve calculated values, restart
  notes, and complete D-pad and trigger prompts.
- Mods with settings only in memory, dynamic menus, or non-standard formats
  need another integration path; file adapters cannot safely edit them.
- Mods without a config learn about changes when you resume, because VISE
  scripts pause with the game.

## Adding a mod

Add a built-in adapter under `src/adapters`, or use a local adapter without
recompiling. See the [adapter guide](docs/ADAPTERS.md) for fields and examples.
Mod authors can instead integrate through the [event protocol](docs/PROTOCOL.md).

## Requirements

- [VISE](https://github.com/letilav0/VISE) 1.2.0 or newer, with its Luau plugin.
- The bridge also has a legacy switch-only fallback for `vise-mod-settings.asi`
  (from vise-apps 0.2.0) under **Pause > Settings**. It has no sliders or
  choices; the packaged mod still declares VISE 1.2.0 as its minimum.

## Documentation

- [Development](DEVELOPMENT.md): setup, architecture, builds, and validation.
- [Adapter guide](docs/ADAPTERS.md): add or customize a file-backed mod.
- [Event protocol](docs/PROTOCOL.md): integrate a cooperating mod.
- [Roadmap](TODO.md): open work and known limitations.
- [Changelog](CHANGELOG.md): feature history and release status.

## License

Universal Settings is licensed under the
[GNU General Public License, version 3 only](LICENSE) (`GPL-3.0-only`).
Copyright (c) 2026 SuperEpicFuntime contributors.

Source and updates: [superepicfuntime/UniversalSettings](https://github.com/superepicfuntime/UniversalSettings).
The same license is included in release payloads.
