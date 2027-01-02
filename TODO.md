# Roadmap

This tracks open work and verification boundaries. See [CHANGELOG.md](CHANGELOG.md)
for feature history and [README.md](README.md#limits) for player-facing limits.

## Active work

- [ ] Review adapter coverage against available mod configs and versions.
  Identify which remaining mods expose settings safely and update adapters
  when supported settings change.
- [ ] Review the native settings API when VISE or GTA VI changes before
  extending integration.

## Later work

- [ ] Investigate VISE Menu binding management. Its local pipe lists bindings
  but does not expose commands to set, clear, or block them. Keep other mods'
  bindings and mouse/keyboard handling untouched.
- [ ] Support VISE Menu extension sliders and choices when its pipe can set
  them; it currently only reads them.
- [ ] Consider analog-speed adjustment when a safe controller-state source
  exists; leave analog sticks unchanged for now.
- [ ] Consider coarse adjustment in other mods' stock VISE settings menus when
  safe step sizes can be calculated.
- [ ] Investigate remaining mods without a standard config:
  - AutoLoot: no documented user config.
  - Clear Water: script-embedded settings and VISE Menu action/key rows.
  - Coil FSD and HUD Manager: VISE storage; HUD Manager also has native settings.
  - Increased Stash Bag Size: always on, with no config.
  - ViceGaragePics: own phone settings; no config file.
  - Calmer NPC Vehicle Reactions: script constants only; no user settings surface.
  - Dynamic Weather & Seasons and Cops Control Overhaul: own menus; verify
    whether their persisted settings are exposed outside those menus.
  - Better Speedometer and Kronos True Traffic: Kerosene-owned settings;
    verify whether a separate file-backed integration is appropriate.
- [ ] Add native text settings when VISE supports text entry.
- [ ] Add native import/export menu entries; both already work through the
  [protocol](docs/PROTOCOL.md#import-and-export).
- [ ] Handle more than 512 native settings and report what does not fit.
- [ ] Revisit formatted currency sliders if VISE adds numeric formatting or
  another native solution; exact dollar amounts currently appear in help.

## Known limitations

- Custom Radio owns its root Pause Menu entry. VISE cannot move another
  plugin's entry into VISE Plugins.
- VISE 1.2's stock float sliders can clamp negative thumbs at zero; values
  remain preserved. This needs a VISE-side rendering fix.
- VISE has no native text entry or numeric formatting. Large integer sliders
  can show scientific notation.
- VISE allows eight tabs per mod and 512 native rows globally. Universal
  Settings targets 24 rows per tab and caps each at 64 for stability.
- VISE does not expose controller triggers, analog axes, or slider input speed
  through its native settings API. Universal Settings polls triggers
  independently when enabled; analog sticks are untouched.
- VISE's native Settings Pages do not expose a custom footer. Controller
  prompts are shown in row help: D-pad regular steps precede L2/R2 coarse
  steps. Live updates require VISE's help-update API.
- Mods with in-memory settings, dynamic menus, or non-standard formats need
  another integration path; file adapters cannot safely edit them.

## Completed

- [x] Added file-backed binding support: restore missing keys without changing
  unrelated config; explicit unset/blocked tokens are opt-in.
- [x] Added L2/R2 coarse controller prompts and live calculated values in
  native help. Long descriptions are shortened before controller amounts.
- [x] Added explicit SteamControllerPlus, Better Partner, Lively NPCs and
  ViseTweaks adapters; preserved cooperating No Witnesses settings over a
  duplicate generic config page.
- [x] Added Windows INI notifications with periodic fallback and tests for
  atomic replacements with unchanged timestamps.
- [x] Updated Subtitles Plus 1.3.0, ViceGarage 0.6.1, ViceGarageBoats 0.5.0,
  Custom Radio 2.1.0, and Fluid Smoke Dynamics 4.1.15. Verified Faster Startup
  1.2.5, GPS Arrows 1.6.0, and x3GPS 0.5.0; fixed config precedence for x3GPS.
- [x] Kept PandaMart's large catalog out of supplemental discovery so its
  explicit settings remain available; capped inferred help to the registry limit.
- [x] Added native Open Mod Menu actions for cooperating mods and custom
  adapters that declare `menu_event`.
- [x] Verified player-managed adapter additions, edits, and removals end to
  end; polling also runs while the native page is paused.
- [x] Added hub interoperability: Better Shopping and Better ATMs work when
  Mod Settings is absent; matching mods are suppressed when Mod Settings or
  Leonida MCM owns them.
- [x] Added configurable `safe`, `default`, and opt-in `aggressive` discovery;
  improved INI/Luau parsing and VISE package discovery.
- [x] Reviewed staged Four Wheel Motel (Car Sleep), Keep It Professional,
  Stable Relationship, Nearby Secrets, and Smart Trunk; none shipped a user
  config or registration suitable for a file adapter.
- [x] Verified GPS Arrows' numeric bounds against its source.
- [x] Verified controller coarse adjustment in-game and limited polling to
  20 ms while the native page is open; Shift uses the fine step when available.
- [x] Verified native pages, Restore Default/All, paused writes, and documented
  live watchers in-game. Restore All covers all tabs of the active mod only.
- [x] Verified Fluid Smoke Dynamics in-game: splitting at 64 rows avoided the
  native row-maker breakpoint. Temporary fixtures confirmed VISE merges a
  ninth tab into its eighth.
- [x] Preserved read-only mod-manager hard links by replacing only the runner's
  link; the staged copy stays untouched.
- [x] Added native, Luau runtime, and end-to-end tests; builds validate locally
  before updating `release`.
