# Roadmap

See [CHANGELOG.md](CHANGELOG.md) for notable changes and release status.

## Active milestones/issues

- [ ] Review and update adapter support for all deployed mods.
  - [x] Added Better Shopping and Better ATMs through their original Mod Settings registrations;
    their controls remain available when that hub is absent and are suppressed when it owns them.
  - [x] Reviewed [Mod Settings](https://github.com/clock-worked/mod-settings) and
    [Leonida MCM](https://github.com/0ping0/Leonida-MCM); suppress matching owned mods while either
    hub is active, without hiding Universal Settings' own entry.
  - [x] Added Adrenaline Plus, MakeWay, Trunk Plus, and Zombix Plus from their deployed
    configs and staged documentation; ranges, defaults, and restart requirements were verified.
  - [x] x3GPS: verified the 0.5.0 settings and live watcher against the
    [original GitHub config](https://github.com/Alexr03/x3GPS/blob/v0.5.0/config/x3gps.ini);
    added route, minimap, arrow, and turn controls with documented defaults and ranges.
- [ ] Review and update adapter support for staged mods that aren't deployed.
  - [x] Checked Four Wheel Motel, Keep It Professional, and Stable Relationship: no user config
    or settings registration was present. Four Wheel Motel and Stable Relationship store internal
    state only; they are not file-adapter candidates as shipped.
  - [x] Checked Nearby Secrets and Smart Trunk: their settings are stored in script code or VISE
    storage, not an original INI config; they are not file-adapter candidates as shipped.
- [ ] Ensure that new settings introduced by mods are correctly detected and handled by the adapters.
  - [x] Added supplemental discovery for unlisted boolean-word settings in explicit adapters;
    numeric and list settings still require an adapter, and authors can opt out.
- [ ] Review mods and documentation for them (check for missing or outdated information from the
  original sources).
  - [x] Added Better Exhaust Flames and Subtitles Plus adapters from their deployed config and
    original documentation.
    - Verified GitHub releases for GPS Arrows 1.6.0, Better Exhaust Flames 1.8.3, and Subtitles Plus
      1.1.0.
  - [x] GPS Arrows: verified numeric bounds in GitHub source and added 20 settings. Unbounded
    config-only values remain excluded.
  - [x] Reviewed sorting: config order is preserved, with source categories and repeated headings
    retained; missing settings follow adapter order.
  - [x] Improved adapter help formatting and added examples for all setting types in the generated
    config.
  - [x] Added display scaling and a visible factor for large numeric values; dollar prices display
    in thousands while configs keep full dollars.
  - [x] Defaulted dollar ceilings to `2000000`, with configurable `max_dollars`;
    existing/default prices above it remain visible.
    - [x] PandaMart's deployed config documents `1000000000` for its prices; the adapter
      now preserves that ceiling without changing other mods' defaults.
  - [x] Verified GitHub releases for [Faster Startup 1.2.5](https://github.com/Zlizz3R/faster-startup/blob/v1.2.5/source/faster-startup.ini), ViceGarage 0.6.0 and ViceGarageBoats
    0.4.0; added new Faster Startup settings without showing them on older configs.
  - [x] Verified [Subtitles Plus 1.2.0](https://github.com/nemojinn/subtitles-plus/blob/v1.2.0/src/SubtitlesPlus.ini);
    added French, cutoff distances, look choices, timing, and
    notices while keeping version-specific settings hidden when absent from older configs.
  - [x] Added No Filter, Help Me! and Sorry Officer! adapters from popular GPL-3.0 GitHub projects;
    only original Luau settings assignments are edited.
  - [x] Added HUD Meters (GPL-3.0), with both documented ViceHook and VISE config paths.
  - [x] Confirmed suggested bounds for GPS Arrows' remaining numeric settings; unbounded source
    values are left untouched unless explicitly changed.
    - GPS Arrows: GitHub source confirms Spacing ≥2, but the mod’s own menu uses 4–60; MaxCount
      1–30; SpacingSeconds 0–5; CurveTurnDegrees 0–90; SpeedLookahead 0–10; GlowIntensity 0–2000;
      GlowRange 0.5–40; MarkerScale 0.2–10; MarkerThickness 0.05–1; MarkerTilt 0–80; KeepAngle 0–80;
      TurnDegrees 10–170; TurnLook 4–60; sign Height 0.5–30; sign MaxDistance 20–400; sign
      MinDistance −20–100.

## Known limitations/issues

- Custom Radio's settings menu still appears at the pause menu root, not under VISE Plugins, cannot
  be overridden due to VISE's API limitations.
- VISE 1.2 native float sliders show negative values correctly, but their thumbs clamp at zero. This
  needs a VISE-side rendering fix.
- Some mods keep settings in memory, generate them dynamically, or store them in non-standard
  locations, making full support challenging.
- VISE's limit of 512 native settings across all native pages may prevent some settings from being
  displayed.
- VISE does not support text entry for native settings, limiting the ability to capture arbitrary
  string values.
- VISE's public native settings API does not expose controller triggers, analog axis values, or
  input speed for slider rows. Universal Settings polls triggers independently by default when
  enabled; analog sticks remain untouched.
- Large native integer sliders may show scientific notation; VISE's public slider API has no numeric
  formatting field.

## Later milestones

- [ ] Consider hooking into other mods' settings menus to provide coarse adjustment support where
  applicable.
  - It would require calculation of coarse step sizes for each slider in the other mods' menus.
  - At least in settings menus that are built using standard UI components and VISE's API.
- [ ] Implement key bindings support.
  - [ ] Restore missing keys without altering unrelated config content.
  - [ ] Consider blocking bindings managed by Universal Settings while allowing other mods to use
    them freely.
  - [ ] Allow unsetting key bindings, with a config option to unset them in the original file or
    block them entirely.
  - [ ] Try to let mods that add mouse and keyboard support bypass Universal Settings' binding
    restrictions.
- [ ] Verify dynamic custom-adapter reload behavior for player-managed files.
- [ ] Support VISE Menu extension sliders and choices when its control pipe can set them; it
  currently only reads them.
- [ ] Consider analog-speed adjustment separately after a safe controller-state source is available;
  leave analog sticks unchanged for now.
- [ ] Investigate settings kept in memory, generated dynamically, or stored in non-standard
  locations or formats.
  - [ ] AutoLoot: no documented user config; Car Sleep: config planned but not shipped.
  - [ ] Clear Water: script-embedded settings and VISE Menu action/key rows.
  - [ ] Coil FSD and HUD Manager: VISE storage; HUD Manager also has its own native settings.
  - [ ] Increased Stash Bag Size: always on, with no config; Nearby Secrets: script config and its
    own phone menu.
  - [ ] ViceGaragePics: own phone settings; no config file.
- [ ] Add native text settings when VISE supports a text entry.
- [ ] Add menu links (`menu_event`) as action rows.
- [ ] Add menu entries for import and export; they currently work through the protocol.
- [ ] Handle more than 512 native settings, VISE's limit across all native pages; report what does
  not fit in the log.
- [ ] Review native settings support in each new VISE version and GTA VI update before extending
  our own.
- [ ] Revisit formatted currency sliders if VISE adds public numeric formatting or another native
  solution becomes available.

## Completed

See [CHANGELOG.md](CHANGELOG.md) for feature history. The items below retain
distinct roadmap context, such as in-game verification and implementation decisions.

- [x] Enabled coarse adjustment by default, confirmed it in-game, and limited controller polling to
  20 ms while the settings page is open.
- [x] Added default and manual coarse steps for sliders and normalized floating-point decreases at
  zero.
- [x] Confirmed that in-memory-only mod menus cannot be observed without a file or protocol event.
- [x] Investigated L2/R2 and analog input: VISE's Luau pad API recognizes L2/R2 and stick axes, but
  does not tick while native settings are paused. Native plugins have no public controller-state
  API; a safe implementation needs VISE-side exposure or opt-in polling that respects the runner's
  input backend.
- [x] Removed the custom Restore All tab action; VISE's public API does not expose the stock
  Y-button confirmation screen.
- [x] Hooked keyboard Shift to temporarily use the fine step on a focused coarse slider; controller
  modifier state and input speed are not exposed.
- [x] Previously confirmed PandaMart's currency choices avoided scientific notation; prices now use
  native sliders as requested.
- [x] Confirmed native settings in-game: individual entries, controller controls, eight tabs,
  Restore Default/All, paused writes, and documented live watchers.
- [x] Ensured settings are visible and modifiable only when their mod is active and loaded.
- [x] Confirmed in-game: splitting Fluid Smoke Dynamics into 64-row tabs stopped the native
  row-maker breakpoint on Gravity.
- [x] Confirmed in-game: the finer Fluid Smoke Dynamics split (24 rows targeted, 64 maximum) and
  native tab handling work; temporary four-, eight-, and nine-requested-tab entries were tested,
  with the ninth merged into VISE's eighth tab.
- [x] Removed the temporary VISE Plugins entries and their build flag from the normal release.
- [x] Fixed the script crash (`missing method 'nativeOffers'`) and added tests using VISE's real Luau plugin and native settings
  code.
- [x] Fixed the missing menu: VISE 1.2.0's own Settings Pages are used; `vise-mod-settings.asi` remains only a fallback
  for older VISE.
- [x] Left existing VISE Plugins entries alone and avoided duplicate `Name Settings` suffix entries; VISE itself
  is excluded.
- [x] Replaced only the runner's hard link when saving a read-only deployed config, leaving the mod
  manager's own copy untouched.
- [x] Compiled built-in adapters into the bridge so adapter updates do not depend on replacing an
  existing `.ini`.
- [x] Built and tested in `build` before updating `release`; added native, Luau runtime, and end-to-end tests.
