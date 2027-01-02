# Changelog

The current [manifest](vmod.json) version is `1.2.0`. Publication status for
the earlier `0.0.7` and historical `0.0.4` versions is unverified.
See [TODO.md](TODO.md) for open work.

## 1.2.0 - 2027-01-02

- Add explicit adapters for Honest Races, x3Inferno, Immersive Clothing,
  Special Weapons Buyable, Under Cover Carry, Side Mission Markers, and the
  VISE Realistic Guns Caliber, Gun Stats, Lethal, Armor Pierce/Realistic Vests
  and Headshot Lethal/Realistic Wounds components.
- Show D-pad Left/Right steps on native numeric sliders immediately before the
  L2/R2 coarse prompt, including the temporary Shift fine step. Keep complete
  controller prompts, calculated values and restart notes within VISE's 255-byte
  help limit; shorten descriptions as needed.
- Mark settings entries added for other mods with `[US]` (Universal Settings);
  keep mod-owned entries and native page titles unchanged.
- Remove native help notes for live, manual-reload and unverified behavior;
  only a required restart is announced.
- Review built-in help for clarity and use native line breaks between distinct
  points without dropping verified settings details. Preserve literal
  semicolons in adapter help and display them as line breaks.
- Update PandaMart to 9.0.2: expose restart-only feature switches, live
  home-life and business-retention settings, and selected new prices. Keep the
  large catalogs out of automatic discovery.

## 1.1.0 - 2027-01-02

- Add explicit SteamControllerPlus detection for haptic gain, crash boost and
  thresholds, and all four paddle bindings. The original config is watched live.
- Add explicit Better Partner and Lively NPCs support, and update Trunk Plus
  and VI Ammo Capacity for settings found in their current configs. Add
  ViseTweaks and Better Exhaust Flames' documented daylight strength.
- Use Windows file notifications for prompt INI refreshes, including atomic
  replacements while paused; retain a two-second scan as a fallback.
- Suppress generic config pages when the same mod cooperates through the
  settings protocol, preserving No Witnesses' native sight slider and settings.
- Correct VISE Menu ownership IDs for Better Partner and Lively NPCs; prune
  stale INI watches when adapters are removed.
- Index INI key lookups and memoize visibility chains during page construction
  to reduce repeated work for large configs and dependent settings.

## 1.0.0 - 2027-01-01

First stable release: native GTA VI settings pages, original-config adapters,
VISE Menu and cooperating-mod integration, and GPL-3.0-only licensing.

### Configuration and discovery

- Ship `plugins/UniversalSettings.ini`; native menu changes and external edits
  stay synchronized. Legacy lowercase config names remain readable for custom
  adapters and settings migration.
- Add `safe`, `default`, and opt-in `aggressive` discovery. Explicit adapters
  win; `discover=0` disables supplemental discovery for a mod.
- Improve INI/Luau parsing: quoted keys and values, URL fragments, inline Luau
  assignments, comments, and nested tables without guessing quoted strings as
  switches. Generic discovery also checks VISE package folders.
- Add player-managed `.ini` adapters under `plugins/universal_settings/adapters`;
  additions, edits, and removals are picked up while running, including while
  the native page is paused.
- Keep missing binding keys distinct from defaults, so Restore Default/All can
  add them without changing unrelated config. Explicit unset/blocked tokens
  are opt-in; no global input is intercepted.

### Native controls and interoperability

- Add L2/R2 coarse adjustment for numeric sliders, enabled by default; holding
  repeats. Poll SDL3/XInput and VISE's GameInput fallback only while enabled
  and the settings page is open. Coarse steps are at least 5% of the effective
  slider range and otherwise balance regular steps against a 20% target.
- Show L2/R2 coarse adjustment icons in native bottom help, along with calculated
  current values for scaled settings. Help uses native line breaks and reserves
  room for controller amounts so VISE's 255-byte text limit does not clip them.
- Show scaled dollar prices in thousands with exact amounts in help. The
  global ceiling is configurable; PandaMart independently honors its
  documented `$1,000,000,000` ceiling. Its large catalog is excluded from
  supplemental discovery.
- Add native **Open Mod Menu** actions for cooperating mods and custom
  adapters declaring `menu_event`.
- Support Better Shopping and Better ATMs through their original Mod Settings
  declarations when that hub is absent. Suppress matching mods owned by active
  Mod Settings or Leonida MCM hubs instead of showing duplicate pages.
- Refresh file-backed values when original configs change externally, including
  while a native page is open.

### Adapters and packaging

- Rename the native bridge to `UniversalSettings.asi`.
- Add Better Exhaust Flames, Subtitles Plus, No Filter, Help Me!, Sorry
  Officer!, HUD Meters, Adrenaline Plus, MakeWay, Trunk Plus, Zombix Plus,
  and x3GPS. HUD Meters supports both documented layouts; Luau adapters edit
  only original settings assignments.
- Update Faster Startup to 1.2.5 and Subtitles Plus to 1.3.0, including
  Portuguese, foreign-language display, nearby radios, live config edits, and
  the external config location.
  Mirror x3GPS native categories/control order and add Sprint Indoors
  keyboard/controller bindings.
- Update ViceGarage to 0.6.1 and ViceGarageBoats to 0.5.0, including their
  documented $10,000,000 price ceilings; add ViceGarage lot priority.
- Update Fluid Smoke Dynamics to 4.1.15 with current light, snow and sand
  settings while hiding obsolete fields when absent; update Custom Radio to
  2.1.0 with its interface language setting.
- Prefer a config beside the installed plugin when duplicate configs exist,
  so x3GPS and similar mods use their active file.
- Add source-verified GPS Arrows ranges and avoid repeatedly scanning settings
  when building large native registrations.
- Add Windows GitHub Actions CI, pinned VISE offline tools, and a release
  artifact. CI validates tests and manifest hashes; it does not deploy.
- License Universal Settings under GPL-3.0-only and include the license in
  release payloads.

## 0.0.4

- **Native settings:** give each mod without its own VISE Plugins entry an
  individual native page. Universal Settings has its own entry; there is no
  combined Mod Settings backup page.
- **Original configs:** preserve comments, formatting, and unrelated values.
  Config sections and explicit headings become native subheaders; repeated
  headings and same-named keys in different sections remain distinct.
- **Built-in adapters:** AnyRack, Fair Races, Faster Startup, Fluid Smoke
  Dynamics, GPS Arrows, GTA6 Custom Radio, Native First Person, Native Quit,
  PandaMart, Sprint Indoors, That RV Life, VI Ammo Capacity, ViceGarage,
  ViceGarageBoats, and Wear Hat/Mask/Glasses. Selected PandaMart prices and
  custom ViceGarage free-property lists are preserved.
- **Controls:** switches, sliders, choices, and Restore Default; per-setting
  restart hints, conditional numeric limits, numeric choice ranges, and suffixes
  such as `%`. Generic discovery recognizes boolean words, not bare `1`/`0`.
- **Pause-menu aliases:** preserve known mod-owned entries such as Custom Radio
  Settings. VISE does not expose a way to move another plugin's root entry.
- **Numeric behavior:** preserve small negative float values; add optional
  formatted currency choices, adaptive 1/2/5 steps, paired fine sliders,
  Shift fine adjustment, and dynamic minimum/maximum dependencies.
- **Large pages:** target 24 rows per tab and cap each at 64 for stability;
  preserve config sections and name tabs from their headings. Restore All
  covers all tabs of the active mod only.
- **Discovery and diagnostics:** use adjacent comments for labels, help, and
  documented boolean defaults; log active adapters, version mismatches, and
  unavailable versions separately without disabling adapters.
- **VISE Menu and reloads:** discover extension switches without duplicating
  file adapters; send direct paused changes; preserve registrations through
  VISE's full Luau reload when a script opts in. Distinguish documented live
  watchers from unverified ones and support targeted native reloads and
  cooperating-script notifications.
- **Protocol:** add a typed registry, persistence, validation, batching,
  import/export, reset, and change notifications.
- **Packaging and contributions:** add a VISE managed-mod manifest and SHA-256
  hashes; synchronize native plugin metadata from the root manifest; add an
  adapter guide and test locally before updating `release`.
