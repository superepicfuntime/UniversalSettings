# Adapter guide

This guide covers built-in and player-managed file adapters. For setup and
validation see [Development](../DEVELOPMENT.md); for the full documentation
index see the [README](../README.md#documentation).

An adapter tells Universal Settings how to read and edit a mod's **original**
config file. It does not patch, ship, or replace the mod's binary. Built-in
adapters live in `src/adapters/*.ini` and are compiled into the Universal Settings
bridge; an adapter file is not separately shipped in `release`.

Start with an adapter when discovery misses a setting, cannot infer its type
or range, or cannot locate the config. Generic discovery is conservative by
default: it recognizes `true/false`, `yes/no`, and `on/off`, plus `1`/`0`
only when adjacent comments identify both states, including inverted mappings.
The opt-in `aggressive` tier can also infer boolean-looking keys and
documented numeric ranges. List options still need an explicit adapter.
The original numeric spelling is preserved when an inferred switch changes.
Mods with neither a config nor a registration cannot use a file adapter;
authors can instead use the [event protocol](PROTOCOL.md).

Discovery checks the runner's `plugins`, `mods`, `mods/vicehook`, and `scripts`
folders, plus matching `plugins`, `mods`, and `scripts` folders inside VISE
packages. It does not scan arbitrary subfolders or infer a config from a
different filename.

Explicit adapters can also discover unlisted settings in their original
config according to the selected tier. Explicit settings win, including
sectionless keys that match anywhere. Discovered settings are removed when
their keys disappear. Use `discover=0` to opt out when supplemental discovery
is unsafe or unwanted, for example for a large catalog.

## Local adapters and settings

The release includes `plugins\UniversalSettings.ini`; Universal Settings also
creates it in the runner on first run if absent. The
[shipped template](../src/config/UniversalSettings.ini) documents all options
beside their keys and includes a commented example. Existing files receive
missing setting comments without removing custom notes. Keep `[settings]` when
adding custom `[mod]` and `[switch]` blocks:

```ini
[settings]
discover_vise_menu = true
controller_coarse = true
discovery_mode = default
max_dollars = 2000000
```

Native menu changes update this file; external edits are reread while the game
runs. Missing keys use the defaults above. The legacy `controller_fine` alias
is accepted for `controller_coarse`. If an earlier release created
`universal_settings.ini` or `universal_settings_config.ini`, its values are
carried over when the standard file still has shipped defaults. The retired
`controller_step_toggle` key is ignored if it remains in an existing file.

Alternatively, put `.ini` adapters in `plugins\universal_settings\adapters`.
The optional folder is checked while the game is running; edits, additions,
and removals are picked up without recompiling, including while the native
settings page is paused. Windows file notifications prompt a refresh; a
two-second scan is retained as a fallback. Built-in adapters take
precedence, then `UniversalSettings.ini`, the legacy `universal_settings.ini`,
and folder files in filename order.
A local adapter cannot replace a built-in ID.

If a mod also registers through the event protocol, prefer that registration
when it owns its settings. A matching generic config page is suppressed while
the cooperating registration is active, so native sliders and choices are not
replaced by inferred switches.

`discovery_mode` controls automatic settings detection:

- `safe`: boolean words only (`true/false`, `yes/no`, `on/off`).
- `default`: safe detection plus `1`/`0` mappings explicitly documented in
  adjacent comments.
- `aggressive`: default detection plus `1`/`0` for boolean-looking keys
  (such as `Enabled` or `show_icons`), and numeric sliders when comments
  document a range (`range 0 to 100`, `min=0 max=100`) or a percent value is
  present. `step`/`increment` comments are honored; otherwise a readable step
  is chosen. Undocumented numeric defaults use the current value.

Explicit settings always win. `discover=0` opts a mod out of supplemental
discovery, not out of its explicit settings. Changing tiers while running
removes inferred settings that no longer qualify.

## 1. Inspect the original mod

1. Find the original mod's download or documentation and its version. Record
   the source in the pull request so reviewers can check it.
2. Find its installed plugin and config paths, relative to the runner. For example,
   `plugins/MyMod.asi` and `plugins/MyMod.ini`, or
   `mods/vicehook/MyMod.asi` and `mods/vicehook/MyMod.ini`.
3. Read a copy of the original config and its comments. Record the exact section
   and key names, supported values, defaults, and any documented range or reload
   behavior. Verify ambiguous behavior against the author's documentation or
   source, not config comments alone. Do not guess a slider range or claim a
   mod rereads its file live without evidence.
4. Check whether an adapter already exists in `src/adapters` for the same mod.
   Update it rather than adding a duplicate. If the mod already provides its own
   VISE Plugins entry, Universal Settings preserves exact `Name` and `Name Settings`
   matches; it cannot detect an existing entry with an unrelated name.
5. Use a copy or disposable fixture for testing; do not edit a game, runner, or
   installed mod as part of repository validation. Keep any private or local
   paths and mod files out of the pull request.

## 2. Write an adapter

Create `src/adapters/my_mod.ini` (lowercase filename, underscores for spaces).
Use one `[mod]` block per built-in file and repeat `[switch]` once per setting,
even for sliders and lists. Player-managed manifests may contain multiple
`[mod]` blocks. This example uses invented names and values:

```ini
[mod]
id=my_mod
name=My Mod
file={dir}/MyMod.ini
requires={dir}/MyMod.asi
restart=1

[switch]
section=General
key=Enabled
label=Enabled
type=toggle
default=1
help=Enables the mod.

[switch]
section=General
key=Count
label=Count
type=integer
min=0
max=100
step=1
default=10

[switch]
section=General
key=Mode
label=Mode
type=list
option=off|Off
option=normal|Normal
option=fast|Fast
default=normal

[switch]
section=Advanced
key=Speed
label=Speed
type=number
min=0.5
max=2
step=0.05
default=1.00
```

### Mod fields

| Field | Meaning |
|---|---|
| `id` | Required, unique, stable ID; prefer lowercase with underscores, e.g. `my_mod`. |
| `name` | Required display name; use the mod's actual name, including capitalization and punctuation. |
| `file` | Required path relative to the runner. `{dir}` is tried as `plugins`, `mods`, and `mods/vicehook`; when `requires` uses `{dir}`, the installed plugin's folder is checked first so a duplicate config elsewhere does not override it. Concrete paths such as `scripts/MyMod.ini` are also allowed. Do not use absolute paths or `..`. |
| `file_alt` / `requires_alt` | Optional repeatable fallback config/plugin paths; checked in order after `file` / `requires`. Use for mods with distinct VISE and ViceHook layouts. |
| `requires` | Optional path to a file that proves the mod is installed, usually its `.asi` or `.dll`. Use `{dir}` if its folder can vary. Without it, an existing config alone is sufficient for discovery. |
| `mod_version` | Optional version the adapter was authored/tested against, e.g. `1.2.0`. Universal Settings warns when the installed plugin's Windows file-version resource differs; trailing zero components are ignored. It still loads the adapter. Plugins without a version resource are reported separately, not treated as mismatches. |
| `create=1` | Optional; only when the original mod works without a config and can use a newly created file. Also set `requires` so the mod can be detected when the file is absent. The file is created on the first change. |
| `restart=1` | The mod reads this config only at startup; the UI tells players to restart. Do not combine it with a live-watcher claim. |
| `discover=0` | Opt out of supplemental discovery under the selected tier. Enabled by default for explicit adapters. |
| `order=adapter` | Keep adapter order instead of sorting by the original config's physical order. Use when matching a mod's native menu. |
| `tabs=categories` | Put explicit setting categories on separate native tabs when they fit within VISE's eight-tab limit; otherwise normal packing applies. |
| `live=watch` | Only when documented or verified that the original mod rereads config changes while running. |
| `live=reload` | The mod documents a manual reload instead of a restart. Native help does not announce it; document a specific key only when verified. |
| `live=unknown` | Optional explicit signal that live behavior is unverified. It is not announced in native help. Omit `live` and `restart` when uncertain; do not claim a live effect. |
| `dollar_cap` | Optional documented minimum ceiling for `format=dollars` settings in this mod. The global `max_dollars` can raise it but not lower it; current and default prices above it remain visible. Does not affect plain numeric settings. |
| `menu_page=ext_example` | Optional VISE Menu extension page ID to suppress a duplicate switch from VISE Menu discovery. Repeat for multiple IDs. This is not a VISE Plugins entry label. |
| `menu_event=example:open_menu` | Optional event for **Open Mod Menu** in the native page. Emits `{ protocol = 1, mod_id = "<id>" }`; use a documented event and the same reserved-prefix rules as `reload_event`. |
| `pause_entry=Custom Radio Settings` | Optional exact label of a mod-owned native Pause Menu entry. Repeat for multiple labels. If it exists, Universal Settings leaves it alone instead of adding a duplicate. VISE does not expose who owns it or let another plugin move it from the root into VISE Plugins. |
| `own_pause_entry=1` | Use when the original mod is known to provide its own native Pause Menu entry, including direct/root entries that do not register through VISE. Universal Settings will not add a duplicate while the mod is installed. |
| `reload_plugin=1` | Optional explicit opt-in to reload the plugin named in `requires` after a change. It must be a VISE native plugin exporting `vise_plugin_init`; plain or ViceHook plugins are not targets. `reload_plugin=filename.asi` names another eligible filename, without a path. |
| `reload_event=example:reload` | Optional custom event for a cooperating mod after a change. Use a documented event; `universal_settings` and `vise.ui_kit.` prefixes are reserved. |
| `reload_scripts=1` | Optional explicit opt-in to VISE's **full** Luau script reload after a change. This is not a targeted script reload; other mod authors own their reload handling. Use only when appropriate. |

### Setting fields

| Field | Meaning |
|---|---|
| `key` | Required exact config key. Key and section matching are case-insensitive; use the spelling from the original file. |
| `section` | The config section without brackets, e.g. `General` for `[General]`. Omit for a root key or a unique key anywhere in the file. Specify it when the same key occurs in multiple sections; otherwise the first matching key is used. |
| `category` | Optional explicit native section/tab name; overrides the original config heading without changing where the key is read. |
| `label` | Required, short player-facing name. |
| `default` | Required for a useful Restore Default. For a switch, use `1`/`0` or `true`/`false`; for a list, use the raw config value, not its displayed label; for a slider, use a number in range. |
| `if_present=1` | Optional; show and edit a setting only when its key exists in the original config. Use for fields introduced in newer mod versions so older configs are not populated with unsupported keys. |
| `restart` | Optional per-setting `1`/`0` override of the mod's `restart` flag. For example, a live language choice can set `restart=0` in a mod whose other settings need a restart. |
| `type` | `toggle` (default), `integer`, `number` (decimal), or `list`. The section is still named `[switch]` for all four. `toggle` can be omitted. |
| `bool_numeric` | For script-backed numeric settings that also accept `true`/`false`; optional `bool_true` and `bool_false` map those literals to numbers. The original boolean spelling is preserved when a value maps back to it. |
| `on` / `off` | Optional pair for a two-state switch written as words other than `true/false`, `yes/no`, or `on/off`, e.g. `on=fix` and `off=off`. They must be supplied together. For `default=1` the `on` state is used; `default=0` uses `off`. |
| `min` / `max` / `step` | For sliders: provide a documented or verified range and step. `integer` is for whole numbers; `number` is for decimal values. |
| `step=auto` | Optional for numeric settings; also used when `step` is omitted. Chooses a readable 1/2/5 step from the range and, for integers, the default magnitude. Explicit steps still win. |
| `fine_step` | Optional smaller positive step for numeric sliders. Adds a second native row labelled `(fine)` next to the original; both edit the same config key and show the same current value. Integer steps must be whole; currency choices do not use it. |
| `course_step` / `coarse_step` | Optional coarse controller step for any numeric slider. Automatic steps balance ten regular steps against 20% of the effective range, with a minimum of 5%; integers use whole steps. Explicit values below 5% are raised. L2 decreases and R2 increases by this amount; it is enabled by default and can be disabled in Universal Settings. |
| `suffix` | Optional literal suffix for numeric config values, e.g. `suffix=%` for `100%`. The native slider shows the number; writing preserves the suffix. |
| `format=currency` | Optional for integer settings (also valid on `[mod]` for all integer settings). Shows readable dollar choices such as `$500K` and `$1M` instead of scientific notation. Current/default values and nearby steps are retained; the original file still stores a number. |
| `format=dollars` | Integer price slider in thousands by default, labelled `($1K)` with the exact current dollar amount in help. The default ceiling is `2000000`; `max_dollars` in Universal Settings can raise it. Current/default prices above the ceiling remain visible. |
| `display_factor` | Optional positive scale for numeric sliders, e.g. `1000` displays `2500` as `2.5`. The label and help show the factor; config and protocol values remain unscaled. |
| `max_if=key\|150` | Optional alternate maximum when another boolean setting is on. `max` remains the normal maximum; use `section.key` if the condition is in a named section. |
| `max_from=section.key` | Optional numeric limit read from another setting, capped by the slider's `max`. Use when the mod documents a shared ceiling, as with ammo capacity. Values above the current ceiling are not shown or overwritten. |
| `min_if=key\|10` | Optional alternate minimum when another boolean setting is on. `min` remains the normal minimum; use `section.key` if the condition is in a named section. |
| `min_from=section.key` | Optional numeric floor read from another setting, raised to at least the slider's `min`. Values below the current floor are not shown or overwritten. |
| `option` | Repeat once for each list choice, as `option=raw|Shown label`. The left side is what the original mod writes; the right side is displayed in the game. |
| `option_current=1` | Keep an unlisted current list value visible and preserve it if unchanged. Useful for custom key bindings. |
| `options=keys` / `options=buttons` | Add standard keyboard keys or controller buttons as list choices; can be combined with explicit `option` entries. Also enables binding handling, including `None` for the mod's `none` value. |
| `binding=1` | Mark an explicit list as a binding, e.g. a custom button combination. If its key is missing, the native choice shows **Missing (restore default)** separately from the default; Restore Default/All writes only that key. `if_present=1` still hides missing keys. Put `binding=0` after `options=keys`/`buttons` to opt out when no explicit unset/block fields are set. |
| `binding_unset=raw` / `binding_block=raw` | Optional documented raw config tokens for unbinding or blocking a managed binding. Adds **Unbound** / **Blocked** when that raw value is not already listed; an existing option keeps its label. An empty raw value is supported (e.g. `binding_unset=`). These only write the mod's own config; they do not intercept keys or change VISE Menu's bindings. |
| `option_range=70\|120\|1` | Optional shorthand for consecutive numeric list values: minimum, maximum, and positive step. The raw and displayed values are the same. It can be combined with explicit `option` entries such as `option=default|Game default`. |
| `help` | Optional explanation shown at the bottom of the screen. Keep it short and factual. `~n~` adds a native line break; Universal Settings also separates sentences and generated details. Use line breaks between distinct points, not within a single point. An unquoted semicolon touching the preceding word is literal; put a space before `;` to start a manifest comment. |

Numeric sliders show D-pad Left/Right and their regular step in bottom help.
L2/R2 show coarse adjustment immediately below when enabled; the D-pad remains
shown when L2/R2 are disabled. Holding Shift on a focused slider temporarily
changes the D-pad step to its fine step, where available. VISE's stock footer
cannot be customized.

VISE caps native help at 255 bytes, including `~n~` and button tokens. Reserve
the full D-pad and trigger prompts first, then calculated current values, scale
and required restart notes; use the remaining bytes for the description. Descriptions
that do not fit are shortened without cutting button tokens. Use short, factual
sentences, one point per line, and `~n~~n~` only when a blank line is useful.
Universal Settings inserts a blank line before controller prompts. Avoid
repeating generated step amounts or restart notes in adapter help. Semicolons
between points become native line breaks rather than appearing at line ends.

The parser supports INI/TOML-style `key=value` lines in explicit config paths
(including `.txt` files that use this format), section headers, and
`;`/`#` comments. Quoted scalar values are supported and keep their quotes when
edited. It does not parse inline tables or arbitrary TOML data types; do not
map those as switches. The native UI has no text-entry control.
Unknown numeric values or list values outside the declared options are not shown;
they are not overwritten. Avoid duplicate `(section, key)` pairs, and do not
invent a range for a number whose safe range is unknown.
Binding lists with `option_current=1` also preserve unlisted current combinations.
Do not assume a mod supports a distinct blocked token; add `binding_block` only
when its original documentation or config verifies it.
For Luau files, it supports top-level entries in `local SETTINGS = { ... }`,
including inline assignments, quoted keys, and comments; nested tables are
not inferred as settings. Quoted boolean-looking strings are not auto-discovered
as switches. For explicit adapters,
set `section=SETTINGS` and use `scripts/name.luau` as both the file and
required path. Only the matching assignment value is edited.

By default, configs with headings follow the file's order: INI/TOML sections
and recognized comment headings such as `; --- Simple: General` become native
subheaders. `order=adapter` explicitly keeps manifest order instead. Existing values are written in
their original style (e.g. `True`/`False`, `Yes`/`No`, `1`/`0`) where possible;
the writer preserves comments and unrelated keys.
Generic discovery can use adjacent comments for help and recognizes `Label:`,
`Description:`, `Help:`, and `Default: true/false` (including `Enabled by
default` / `Disabled by default`). Default comments may include punctuation
or a parenthetical explanation. Explicit adapter labels, help, and defaults
remain authoritative.

## 3. Test the adapter

From a Windows checkout with Visual Studio C++ Build Tools, a Windows SDK, and
a VISE 1.2.0+ **source tree** (not only the distributed runner):

```powershell
.\scripts\build.ps1 -ViseSdkPath 'C:\path\to\VISE\sdk\include' -TestNative
```

This compiles the adapter into the bridge and runs native tests. They check every
built-in adapter for unique mod IDs, unique setting IDs, labels, paired switch
states, and defaults that can be displayed. They cannot verify the original mod's
real config or behavior. **Do not use `-SkipNative` to validate a new adapter**:
it retains the old bridge and does not include your new file.

For a substantive adapter, add focused tests in `tests/native.spec.cpp` with a
small original-style fixture (not a full third-party config) for:

- locating the mod and its real relative path;
- reading existing values, including any nonstandard two-state words or list values;
- writing a changed value without altering comments, other keys, or formatting;
- distinguishing repeated keys in different sections, if relevant;
- hiding unsupported values rather than guessing, if relevant.

For a fuller test, see [Development](../DEVELOPMENT.md) for the optional
real VISE/Luau end-to-end fixture. It reads a supplied runner's configs and
tests copies under `build`; it does not deploy anything. The in-game menu and
whether the original mod applies a change require separate manual verification.
Report them as untested if not verified.

## 4. Submit a pull request

1. Fork the repository on GitHub and create a branch, e.g. `adapter/my-mod`.
2. Commit the adapter and focused tests. Update the built-in support list in
   [README.md](../README.md#built-in-support) for a new mod. Do not include
   `build/`, `release/`, third-party binaries, full third-party configs, or
   local runner paths.
3. Push your branch and open a pull request against the default branch. For a
   GitHub checkout, `gh pr create` is an alternative to the web UI.
4. Include the mod name/version, a public documentation or download link if
   available, the original plugin/config paths relative to the runner, and
   evidence for defaults/ranges and live/restart behavior. List what you tested
   and explicitly note if in-game behavior was not tested.

## Agent prompt

Paste this into your coding agent after opening this repository. Replace the
placeholders and supply the original config/documentation as permitted. Do not
ask it to download or copy a third-party binary into the repository.

```text
Add an official Universal Settings file adapter for <mod name>, version <version>.
Read docs/ADAPTERS.md and existing src/adapters/*.ini before editing.
The mod documentation is <URL or supplied text>. Its installed plugin is
<runner-relative plugin path> and its original config is <runner-relative config path>.
Here is the relevant original config or a permitted excerpt: <paste it here>.
If a file is supplied locally, read it only; do not edit it or the installed mod.

Create or update src/adapters/<mod_id>.ini. Preserve the original section/key
names and supported values. Use explicit labels and defaults, and add only
documented ranges and list options. Do not guess live/reload behavior or patch
the mod. Do not add third-party binaries or full configs to the repository.
Add focused tests for parsing/writing and edge cases in tests/native.spec.cpp;
use small, original-style fixtures, not third-party file copies.
Update README.md's built-in support list if needed.
Run .\scripts\build.ps1 -ViseSdkPath '<path to VISE source>\sdk\include' -TestNative.
Do not deploy or edit any runner/game directory. Summarize changes, tests, and
anything you could not verify so I can open a pull request.
```
