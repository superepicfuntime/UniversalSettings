# Universal Settings protocol

Protocol version `1` uses VISE's cross-language event bus. Payloads are
JSON-compatible, so both Luau scripts and C++ plugins can participate.
See [Development](../DEVELOPMENT.md) for setup and validation or the
[README](../README.md#documentation) for the documentation index.

## Other settings hubs

Universal Settings listens for [Mod Settings](https://github.com/clock-worked/mod-settings)
declarations (`mod-settings:declare`, version 1). When that hub is absent,
Universal Settings provides a native page and sends `mod-settings:values` and
`mod-settings:changed` to the original mod. When the hub is active, Universal
Settings suppresses matching declarations and file-backed IDs from
`plugins\mod_settings\*.json`. Mod Settings list values are one-based; Universal
Settings converts them to and from displayed option strings.

[Leonida MCM](https://github.com/0ping0/Leonida-MCM) uses a separate
`mcm.v1` protocol. Universal Settings hides only matching IDs registered by
that hub while it is active; it does not implement or replace its protocol.
Hub presence is detected from loaded VISE modules, not just installed files.
Universal Settings' own page remains available.

## Native GTA VI Settings

Registered settings appear under **Pause > VISE Plugins** as a dedicated entry for
each mod without its own entry, drawn by VISE 1.2.0's native Settings Pages.
Entries created by Universal Settings end in `[US]`; the native page title stays
the mod's original name. Mod-owned entries and Universal Settings' own entry
are unchanged. There is no combined backup page:

| Setting | Control |
|---|---|
| `boolean` | Switch |
| `integer`, `number` with `min` and `max` | Slider; `step` sets how far it moves. `fine_step` optionally adds a paired native row with a smaller step. |
| `enum` with up to 128 options | Choice |
| `string`, or a number without a range | Not shown |
| `mod.menu_event` | **Open Mod Menu** action row; it opens nothing itself, but emits the mod's event |

Read-only settings are not shown either. They remain readable through protocol
snapshots but cannot be changed through `set` or `import`, and are skipped by
reset. On older VISE, switches alone are offered to `vise-mod-settings.asi`.

## Lifecycle

Universal Settings listens before emitting:

```text
universal_settings:discover
```

Every cooperating mod should publish its registration when it receives this
event. A mod should also publish once during its own initialization, covering
either load order.

## Register a mod

Emit `universal_settings:register`:

```luau
vise.events.emit("universal_settings:register", {
    protocol = 1,
    mod = {
        id = "example_mod",
        name = "Example Mod",
        description = "Example gameplay options.",
        menu_event = "example_mod:open_settings", -- optional
    },
    settings = {
        {
            id = "enabled",
            label = "Enabled",
            type = "boolean",
            default = true,
            description = "Enables the mod.",
        },
        {
            id = "traffic",
            label = "Traffic",
            type = "enum",
            default = "normal",
            options = { "light", "normal", "heavy" },
        },
        {
            id = "density",
            label = "Density",
            type = "integer",
            default = 50,
            min = 0,
            max = 100,
            step = 5,
        },
        {
            id = "profile",
            label = "Profile Name",
            type = "string",
            default = "Default",
            max_length = 32,
        },
    },
})
```

IDs must match `[A-Za-z0-9][A-Za-z0-9._-]{0,63}`. Labels and descriptions
must be non-empty strings of at most 256 bytes when present. In native help,
use `~n~` for explicit line breaks; literal newlines are converted to spaces.
Use short, factual sentences and put distinct points on separate lines. Native
help is capped at 255 bytes including tokens: D-pad and trigger steps, calculated
values and required restart notes are reserved before the description. A blank
line separates controller prompts; do not repeat generated steps or restart notes.
A registration replaces the previous definition for the same mod ID while preserving values that remain valid.
If a generic `config_<filename>` page (`sync = true`) matches a cooperating mod ID after
ignoring case and punctuation, the cooperating registration takes precedence
in either load order. For example, `config_NoWitnesses` is suppressed when
`no_witnesses` registers.
Each registration supports up to 16,383 settings. The native switch provider
supports 16,383 switch slots globally; native Settings Pages separately limit
rows to 512 globally. Spread large registrations across ticks to avoid VISE's
queued-event limit.

Large registrations can be split into `batch = { index = 1, total = 3 }`
through `batch = { index = 3, total = 3 }`. Each event repeats the same mod
and sends a contiguous subset of settings in `settings`. The registry applies the
registration only after all chunks arrive. Chunks are limited to 1,024 per mod;
use small chunks (for example 16 settings) to stay under VISE's event-node
limit, and spread very large registrations across ticks.

`mod.menu_event` optionally names an event that opens the mod's own menu.
VISE 1.2 shows **Open Mod Menu**, even when there are no settings. Selecting
it emits `{ protocol = 1, mod_id = "<id>" }` on the named event. It does not
alter a setting or emit a settings-change event. The older switch-only provider
does not show actions. Event names allow letters, digits, `:`, `.`, `_`, and
`-`, and may not start with `universal_settings` or `vise.ui_kit.`.

`mod.sync = true` is for a mod whose own file holds the values: each setting's
`value` replaces what Universal Settings stored earlier. `mod.menu_pages` lists
the mod's VISE Menu page ids (such as `ext_my_mod`), so discovery does not offer
them a second time.
`mod.pause_entries` optionally lists exact native Pause Menu labels owned by the
mod (for example `["Custom Radio Settings"]`). If VISE reports that a label is
already registered, Universal Settings leaves it alone instead of adding a
duplicate. The public VISE API does not expose ownership or a way to move that
entry from the root into VISE Plugins.
`mod.owns_pause_entry = true` is for a mod known to own a native pause entry
even when it inserts that row directly rather than registering through VISE.
Universal Settings then omits its own entry while the mod is installed.
`mod.category_tabs = true` puts explicit categories on separate native tabs
when they fit within VISE's eight-tab limit; otherwise normal packing applies.

`mod.reload_event` optionally names an event for the mod to reread its own
configuration. Cooperating mods can also subscribe to `universal_settings:reload`;
the payload is `{ protocol = 1, mod_id = "<id>" }`. Changes are debounced for
one second. This is a notification, not a forced Luau VM reload: VISE's public
force-reload API reloads every watched script. `mod.reload_scripts = true`
opts into that full reload after changes; Universal Settings preserves its
registrations across it. Mod authors own their own script reload handling.

Supported setting fields:

| Field | Applies to | Meaning |
|---|---|---|
| `id`, `label`, `type`, `default` | all | Required definition fields |
| `description` | all | Optional UI help text; `~n~` adds a native line break |
| `min`, `max`, `step` | integer, number | Numeric constraints |
| `fine_step` | integer, number | Optional positive step smaller than the coarse step; integer values must use a whole fine step. Both native rows edit the same setting. With `step`, values must align to `fine_step` instead of the coarse step. |
| `coarse_step` / `course_step` | integer, number | Optional controller step at least as large as the regular step. Automatic values balance ten regular steps against 20% of the range, with a minimum of 5%; explicit values below 5% are raised. L2/R2 apply it to the focused slider. |
| `format` | integer, number | Optional `dollars` denotes a dollar slider; `currency` is an integer-only choice format for readable dollar amounts |
| `display_factor` | integer, number | Optional positive scale for native display; values sent through the protocol remain unscaled |
| `ui_step` | integer, number | Optional UI step that does not impose alignment on protocol values; `step` still enforces alignment when present |
| `max_length` | string | Maximum length, from 1 through 1024 |
| `options` | enum | Non-empty array of unique string values |
| `category` | all | Optional section name; uncategorized settings share `"Settings"` |
| `category_id` | all | Optional stable identity for repeated section names; `category` is still the displayed heading |
| `category_tabs` | mod | Optional boolean; puts explicit categories on separate native tabs when they fit within VISE's eight-tab limit. |
| `visible_if` | all | Optional same-mod dependency; see below |
| `menu_row` | boolean | Optional VISE Menu row name for direct switch routing; separate from the setting ID |
| `restart` | all | Optional boolean; `true` visibly marks a setting as requiring a game restart |
| `value` | all | Current value; used only with `mod.sync` |
| `read_only` | all | Optional boolean; not shown in native Settings and cannot be changed through `set` or `import`; reset skips it. |

Universal Settings replies on `universal_settings:result`:

```luau
{
    protocol = 1,
    operation = "register",
    mod_id = "example_mod",
    ok = true,
    error = nil,
}
```

### Categories and dependencies

On the page a mod gets one section, or one per `category` when its visible
settings have several. Categories appear in the order they are first
encountered. Settings without one belong to `"Settings"`. An optional
`category_id` distinguishes repeated headings with the same displayed name;
`category` remains the visible heading. Config adapters provide these fields
automatically from the original INI/TOML layout.

`mod.live` optionally describes a known live path: `watch` for a config file
that the mod rereads, `menu` for VISE Menu controls, `reload` when the mod documents
a reload rather than a restart, or `unknown` when live
behavior is unverified. `setting.menu_row` names a VISE Menu row for a direct
toggle route; it is separate from the setting ID. Native help only announces
when a restart is required, not live, manual-reload, or unverified behavior.

Use `visible_if` to show a setting only when another setting in the same mod
matches a condition:

```luau
{
    id = "advanced",
    label = "Advanced Options",
    type = "boolean",
    default = false,
    category = "Gameplay",
    visible_if = { setting = "enabled", equals = true },
}
```

Specify exactly one of `equals` or `not_equals`. The comparison must be a
valid value for the referenced setting; comparisons are type-sensitive, so
`false` and `0` are different values. Dependencies may chain, but may not
form a cycle or reference an unknown setting. Hiding a parent also hides its
dependent settings. A hidden setting retains its value and remains editable
through `universal_settings:set`; visibility only affects the UI.

## Receive changes

Listen for `universal_settings:changed`:

```luau
vise.events.on("universal_settings:changed", function(change)
    if change.protocol == 1 and change.mod_id == "example_mod" then
        if change.setting_id == "enabled" then
            local enabled = change.value
            -- Apply the value on the script tick.
        end
    end
end)
```

The payload contains `protocol`, `mod_id`, `setting_id`, `value`, and
`source`. Source is `"registration"` for the initial persisted-value snapshot,
`"native"` for a change in the menu, `"event"` for a requested change, `"reset"`
for values restored to defaults, and `"import"` for imported values. Universal
Settings emits one registration snapshot event per setting after accepting a
registration, so the mod can apply persisted values immediately.

## Request a change

Emit `universal_settings:set`:

```luau
vise.events.emit("universal_settings:set", {
    protocol = 1,
    mod_id = "example_mod",
    setting_id = "density",
    value = 75,
})
```

The request is validated and persisted before a change event is emitted.
Success or failure is reported through `universal_settings:result` with
`operation = "set"`.

## Restore defaults

On the page, the game's Restore Default and Restore All use each setting's
`default`; Restore All covers every tab of the active mod, not other mods.
A mod may also request a reset, which includes hidden settings:

```luau
vise.events.emit("universal_settings:reset", {
    protocol = 1,
    mod_id = "example_mod",
    category = "Gameplay", -- optional; omit to reset every category
})
```

Only changed settings emit `universal_settings:changed` events with
`source = "reset"`. `universal_settings:result` reports `operation = "reset"`.
The reset is atomic: if persistence fails, no settings change and no change
events are emitted.

## Import and export

Request a snapshot of all currently registered mods:

```luau
vise.events.emit("universal_settings:export", { protocol = 1 })
vise.events.on("universal_settings:exported", function(payload)
    if payload.protocol == 1 then
        local snapshot = payload.data
        -- Store or transfer snapshot through your own mod-specific mechanism.
    end
end)
```

The snapshot is JSON-compatible and versioned:

```luau
{
    schema = "universal_settings.values.v1",
    mods = {
        example_mod = { enabled = true, density = 75 },
    },
}
```

Import a complete or partial snapshot:

```luau
vise.events.emit("universal_settings:import", {
    protocol = 1,
    data = snapshot,
})
```

All referenced mods and settings must exist and be registered; an unknown
mod or setting rejects the entire request. Settings absent from a referenced
mod retain their values; mods absent from the snapshot are unchanged.
The import is atomic: invalid values, read-only settings, or persistence
failure reject the whole request. Changed values produce
`universal_settings:changed` events with `source = "import"`.
`universal_settings:result` reports `operation = "import"`.

## Unregister

Emit `universal_settings:unregister` with `protocol` and `mod_id` from an
`on_unload` handler when the mod is removed. Values are retained so reinstalling
or reloading the mod restores its settings.
