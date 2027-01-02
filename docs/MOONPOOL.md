# Moonpool agent guide

Use this file as a project instruction for agents that manage a GTA VI mod
through Moonpool Mod Manager. Copy it into a mod project (for example,
`docs/dev/Moonpool.md`) and add a link to it from that project's `AGENTS.md`:

```markdown
- [Moonpool Mod Manager instructions](docs/dev/Moonpool.md)
```

This guide also applies to agents working in the Moonpool repository itself:
use available MCP browser or desktop/UI tools to validate changes and features
automatically. Prefer fake-backend browser workflows and isolated native
builds; do not treat the user's live deployment as a test fixture. The backup
and approval rules below apply when live validation is explicitly needed.

[Feature checklist](#feature-validation-checklist) ·
[Config editor](#mod-configuration-editor) ·
[MCP test recipes](#mcp-test-recipes) ·
[Desktop/UI workflows](#if-only-mcp-desktopui-automation-is-available)

## Connection and boundaries

- First discover the MCP tools actually available in the current session. Do not
  assume a tool name, server URL, or that Moonpool is connected. This repository
  does not ship a Moonpool MCP server or define a public MCP endpoint; its
  commands below are native Tauri IPC names, **not** MCP tool names. If a
  Moonpool integration is available, use its advertised tool schemas and
  translate these operations to those tools. If none is available, an MCP
  desktop/UI tool that can control the running Moonpool window is an
  alternative; use the visible controls listed below. Otherwise report the
  limitation and ask the user to perform the action. Do not claim success.
- Use Moonpool for staging, deploying, enabling, disabling, verification and
  rollback. Do not copy files manually into the game folder, modify Moonpool's
  SQLite catalog, edit staged payloads, or change another mod's files to work
  around a missing integration or a conflict.
- The mod project's build/package command may write its own output (for example
  `release/`), but do not assume that a particular path or command exists.
  Inspect the mod project's instructions and build script. Hand the resulting
  artifact or source folder to Moonpool; a local archive and a watched folder
  are different source types.
- Confirm the intended mod, version, and active deployment profile before
  changing anything. Staging is not deployment. Deploying or enabling changes
  the game folder and is not implied by a request to inspect, stage, or verify.
  Ask before deploying or enabling unless the user has already authorized that
  action. Ask before disabling, removing, rolling back, changing ownership,
  overwriting files, or changing settings or profiles.
- Do not launch the game, install third-party scripts, or use a symlink strategy
  without explicit authorization. Moonpool does not execute third-party
  installation scripts. Do not expose credentials, tokens, or unrelated local
  data in diagnostics.
- In a mod repo using this guide as a submodule, the guide is a reference,
  not a reason to modify the submodule checkout. Update it explicitly only
  when requested; do not stage or commit submodule changes as a side effect
  of testing another mod.

## Validating Moonpool changes with MCP

1. Start with focused existing tests, then use available MCP browser/desktop
   tools to exercise the changed feature end to end. For browser tests, use
   `npm run dev` and the fake backend in `tests/ModManager.Tests/ui/`; it
   never touches a real catalog. The documented command and injection example
   are in [DEVELOPMENT.md](../../DEVELOPMENT.md#testing). For a native test,
   build with the separate identifier `moonpoolmodmanager.uitest` as shown
   there and use disposable staging and game folders, never the user's folders.
2. Choose observable assertions: visible controls and labels, disabled or
   busy states, expected results, and errors for negative cases. Use a fresh
   UI snapshot after each action. For a feature that affects a live
   deployment, do not equate a fake-backend pass with live verification;
   report both separately if you did both.
3. If a live deployment is necessary, obtain explicit approval for the
   intended action and scope before modifying it. Read-only live inspection
   is allowed when available; it is not permission to deploy, enable,
   disable, remove, switch profiles, change folders, launch the game, or
   overwrite files. Do not assume another mod or the user's current profile
   is expendable. Prefer a disposable fixture or separate test profile when
   possible; switching profiles can itself disable mods in the current
   profile, so get approval before doing that.
4. Before a live mutation, record the active profile, mod ID, current
   version/status, relevant game-relative destinations, and dependency or
   ownership conflicts. Use **Settings > Backup & restore > Database Catalog
   Backup > Export Catalog** to create a SQLite snapshot in a user-approved
   backup location; confirm it exists and is nonempty. Optionally export
   **Mod Configuration** too for readable metadata; it is not a substitute
   for the database or files. Never copy a live SQLite database manually
   while Moonpool is running.
5. For each affected destination that already exists, preserve an independent
   backup before the mutation (copy the file to an approved backup location
   outside the game folder, retaining its relative path; do not hard-link or
   symlink the backup). Verify that the backup exists and matches the original
   by hash or byte comparison. Back up edited managed files and unowned
   destinations too if they might be affected. For a mod version being
   replaced, preserve the original artifact and verify any existing Moonpool
   backups needed for rollback. Do not assume a catalog export includes
   staged files, archives, game files, or machine-specific folder paths.
6. If a backup cannot be created or verified, or a conflict requires an
   unapproved overwrite, stop and ask; do not use direct filesystem writes
   to bypass the failure. After an approved live mutation, verify the target
   status and affected destinations; record the backup location and any
   remaining errors. If a recovery is needed, ask before restoring, and use
   Moonpool's supported rollback where possible. Report clearly if a live
   test or backup could not be completed. Do not publish private paths,
   backup contents, or unrelated user data.

### Choosing a safe test surface

| Surface | Use it for | Limitations |
| --- | --- | --- |
| Browser with fake backend | Navigation, filters, selection, dialogs, loading, errors, accessibility, import review, and command arguments. | The mock can return success without touching any filesystem. It cannot prove a real file, journal, backup, or rollback worked. |
| Native app with isolated identifier | Real Windows pickers, IPC, archives, file placement, configuration writes and rollback. Build with `moonpoolmodmanager.uitest` and disposable staging/game directories. | The debug build can share the checkout's output path with another instance; do not launch it twice or replace an existing running binary. Keep fixture paths outside real game folders. |
| Rust core tests | Filesystem safety, archive validation, database migration, staging recovery, ownership, config merge and rollback. | Use temporary directories, never real game data. A passing core test does not prove UI wiring. |
| Live Moonpool, read-only | Confirm current profile, version, status, diagnostics, source, or a visible feature without mutation. | Do not assume read access implies approval to mutate, launch, change profiles, or clear evidence. |
| Live Moonpool, mutation | A feature that cannot be validated safely in isolation and is explicitly approved. | Follow the backup and approval steps above. Stop when backups cannot be verified or a conflict needs an unapproved choice. |

When an MCP capability is missing, say exactly what is unavailable: browser
tools, desktop/window control, native picker interaction, or access to the
machine hosting Moonpool. Do not claim a failed connection, inaccessible
dialog, timeout, or missing permission as a passed test. Do not use another
tool to bypass a denied permission or a native approval.

## Feature validation checklist

Use the following as a menu: validate the affected feature and a nearby
negative case, not every unrelated feature for every change. Record the MCP
surface (browser, native desktop, or unavailable), whether it used fake or
isolated data, and what actually happened. For a test against the real
deployment, identify the approved scope and verified backups separately.
Where a workflow says **Verify Files**, the visible toolbar label may be
**Verify**; its accessible name is **Verify Files**.

| Feature | MCP/UI workflow | Assertions and guardrails |
| --- | --- | --- |
| Navigation and keyboard | Use the sidebar, top-bar **Go back** / **Go forward**, and **Search library**; try Tab, Enter, Escape and mouse back/forward when supported. | Active view changes; history returns to the prior view; new navigation clears forward history; top-bar search focuses Library search; Escape closes an idle modal. Do not tab into another app or click a hidden control. |
| Dashboard | Read **Mods**, **Deployment**, **Updates**, **Library Snapshot**, and **Recent Activity**; use **Check** / **Check updates** and **View Library** when appropriate. | Counts and status match the catalog; a failed update remains distinguishable from a successful check; `Last checked` and known-unsupported sources are not treated as fatal. Do not click **Launch Game** as a substitute for a test. |
| Discovery | Search through **Search mod websites**, then use **Filter by source**, **Filter by category**, **Sort discovery results**, and **Previous page** / **Next page**. | Old results disappear while loading; spinner/status is visible; empty search reloads defaults; clear buttons restore focus; a matching runner shield is shown only for confirmed compatibility and exposes its tooltip; VISE/ViceHook requirements are hidden; other requirements remain. A listing's **Add Mod** prefills review, it does not stage. |
| Git and website imports | In Add Mod select **Git repository or mod page**, enter `owner/repo` or a supported URL, then **Check stable release**. Inspect asset cards and **Download & Review**; **Import downloaded file** is a separate manual path. | Windows/generic assets remain selectable, explicit Linux assets are hidden; if multiple assets are supported, verify selection. Known Git URLs entered as manual sources link automatically. Unsupported, rate-limited or browser-challenged sources should not produce repeated automatic errors. Do not download untrusted content just to test a label; use a fake backend or a known fixture. |
| Archive, folder and standalone imports | Select the relevant source, picker and review; test a fixture with known file paths and a fixture that should be rejected. | Identity, version, destination and exclusion decisions survive review. `.asi` suggests `plugins/`; generic `.dll` suggests `mods/`; companions preserve relative layout; `addon-packs/` maps to `mods/addon-packs/`. Unsafe archive paths and links must fail without writing. A folder source is watched; an archive is not. |
| Mod metadata and dependencies | Inspect a fixture with `vmod.json`, `mod.json`, `mods.json` or `vise.mod.json`; open **Dependencies (Optional)** in Add Mod or **Edit > Dependencies**. | Missing or inconsistent metadata warns without blocking normal review; explicit VISE package mappings and dependency requirements are retained. Use **Add dependency**, `Dependency N mod ID`, min/max comparisons and **Optional**; optional dependencies warn differently from required ones. Complex ranges stay visible as an existing range and are not erased by toggling Optional. |
| Custom compatibility | In **Settings > Backup & restore > Custom mod compatibility**, use **Import compatibility file** or **Open compatibility folder**; inspect an eligible mod fixture. | Declarative options can select optional assets and destinations; excluded documentation/images stay excluded; options default as declared. The Epilogue VI bundled rule offers Extended Home Life. Rules are data, not executed scripts. Do not import untrusted rules into a live profile for a test. |
| Library sorting and selection | Search, select **Filter mods** and **Sort mods**, then select a row or checkbox; use Shift-click/Shift-space where supported. | Search and filters preserve selected mods; header selection applies to visible results; bulk action scope matches selection; clear selection returns to global actions. At minimum and default window widths, selected actions remain reachable without horizontal toolbar overflow. |
| Conflict and dependency diagnostics | Use **Review conflicts and dependencies** beside the mod count. Expand **Resolved conflicts** when present; inspect owner and claimant for each destination. | Ownership, warnings, suggested versions and destinations are distinct; a resolved overlap no longer warns. Editing a dependency ID or choosing a conflict winner is a mutation: obtain approval before applying it. Missing dependencies warn but do not block deployment. |
| Deployment, enable and disable | Use a single row, **Deploy Selected** or **Deploy All**, and **Verify Files**; test conflict and failure fixtures separately. | Planning precedes apply; conflicts require explicit resolution; selected dependencies are ordered first; failures do not report unrelated mods as deployed. Disabled mods stay disabled on update unless explicitly enabled. Disabling retains staged versions. |
| Updates and folder changes | Use **Check All Updates**, an individual **Update to `<tag>`**, **Edit > Review releases**, or **Update All / Update Selected**. For a folder fixture, compare known changed/added/removed paths. | Safe existing-file updates reuse prior decisions; new files or changed metadata require review; explicit asset selection is remembered; conflicts remain staged; disabled updates stay staged. Folder version iterators and absent metadata behavior should be checked with fixtures, not live sources. |
| Versions, rollback and cleanup | Open row **Versions**, select **Staged version**, and inspect **Deploy selected version**, **Roll back to previous**, **Review / reset staging**, **Remove Version**, and **Remove old versions**. | Selected/enabled versions and at least one version remain protected; rollback uses a previous successful deployment, not merely an older version; reset restores only matching hashes. Removing or cleanup requires approval and confirmation; do not use it to clear a failed test. |
| Mod configuration editor | Use row **Mod settings** and the [config editor procedure](#mod-configuration-editor). | Text, primary selection, save, restore defaults, merge preview, backup preview/restore and unsaved-change protection work independently. Read-only staged defaults are not editable; a deployed game file is required to save. |
| Mod editing | Use row **Edit**; inspect **Mod details**, **Sources**, **Dependencies**, **Deployment**, and **Exclusions**; use **Save changes** only when authorized. | ID/name/source changes are persisted together; case-only ID edits are allowed; version labels stay fixed. Verify destination/config flags, strategy, and exclusions for the selected staged version. Failed saves offer **Revert** to the last saved draft; cancel/close without saving for read-only inspection. |
| Profiles, folders and launch | In **Settings**, inspect **Folders**, **Profiles**, **Launch**, and **Deployment**; do not click **Launch Game** unless requested. | Active profile and configured paths are explicit; switching may disable the previous profile's mods; staging is shared across profiles; the setup wizard and failed saves can revert safely. The wizard uses **Wizard staging folder**, **Wizard game folder**, **Wizard deployment strategy**, **Next**, and **Finish setup**. Launch is blocked during critical operations; an open launcher alone does not mean the game is running. |
| Backups and shareable lists | Use **Settings > Backup & restore**; inspect **Mod Configuration**, **Shareable Mod List**, **Database Catalog Backup**, and **Old staged versions**. | Catalog export does not include staged payloads, archives or game files; configuration import reports missing items and does not deploy; mod-list import compares only. Cleanup preserves latest/profile-selected/enabled versions. Never restore a live backup without explicit approval. |
| Moonpool updater and VISE | Inspect **Settings > Mods & updates** or Dashboard **Native Mod Loader · VISE**. | Moonpool's own update and VISE are distinct; inspect stable versions, Windows assets, staged versus deployed status, and explicit selection. Moonpool exposes **Check for Moonpool updates**, **Release notes**, **Download update**, and **Restart and install**; VISE exposes **Check Release** and **Choose another asset** when appropriate. Do not install an app update or VISE in a live deployment merely to validate a label. |
| Activity and notifications | Open **Activity**; inspect **Errors**, **Details & possible fixes**, **Filter history by mod**, and **Profile History**. Trigger an isolated failure if needed. | Repeated errors are grouped; clearing one error leaves others and successful history; dismissal is not deletion; the sidebar only flags unread non-minor errors. **Copy error** should preserve the full message. Do not clear real history during diagnosis. |
| Accessibility and layout | Use MCP accessibility snapshots; test keyboard focus, dialog focus trapping, clear buttons at narrow widths, and visible scroll hints. | Named inputs and icon actions remain discoverable; clear controls retain focus; dialogs close with Escape when idle; feedback does not shift the layout; overflow hints only appear when content actually scrolls. |

### More feature-specific assertions

- **Import mapping:** use a fixture with a root `helpme.luau` and sibling
  `helpme/answer.opus`; the companion should map to
  `scripts/helpme/answer.opus`. A root `.asi` or `.lua` can identify
  companions as well. For wrapped archives, verify the destination starts
  under the intended runtime folder, not the archive's wrapper directory.
- **Metadata fallback:** try missing metadata, malformed metadata, native
  files with `mods.json`, and VISE `vise.mod.json`. The first two should not
  silently invent an identity when it is ambiguous; explicit VISE package
  mappings remain authoritative. `min_vise_version` and `max_vise_version`
  are inclusive minimum/maximum VISE requirements. ABI `1.10` maps to VISE
  `1.1.0`, and ABI `1.11` to `1.2.0`; unknown ABI values must not be guessed.
- **Runner compatibility:** a confirmed icon should appear only for the
  configured runner; unknown and mismatched runners should show no icon.
  Test a mismatch and a match separately. Hover or keyboard-focus the icon
  to verify its explanation. VISE satisfies ViceHook compatibility; VISE's
  own version is not proof of a particular ViceHook version.
- **Folder updates:** known changed paths should reuse earlier decisions;
  added runtime files and removed runtime files need review. Repeated
  manifests should suggest the next unused iterator (`1.0.0-1`,
  `1.0.0-2`), not overwrite an immutable version. Verify that a disabled mod
  can show/check/stage an update without becoming enabled.
- **Library ordering:** default sort prioritizes notices/updates first except
  disabled mods, then staged and deployed groups; explicit name sorting
  does not apply that same priority. Other options are **Date Added
  (Newest)**, **Date Added (Oldest)**, **Update Status**, and **Source**.
  Search is not a source filter; `Filter mods` options include **All mods**,
  **Updates**, **Staged**, **Enabled**, **Disabled**, and **Issues**.
- **Deployment modes:** auto prefers hard links on the same volume and
  copies otherwise; hard-links-only has no fallback; copy-only always
  copies. Symbolic links are opt-in and require filesystem support. Use
  disposable paths to assert the mode and never enable symlinks merely to
  make a fixture pass.
- **Conflict resolutions:** unowned destinations offer **Skip file** or
  **Back up and replace**; edited managed files offer **Keep changes**,
  **Discard changes**, or **Skip file**. Overlapping mods offer **Use
  `<owner>`** or **Use `<current mod>`**. An excluded managed file that is
  still deployed can offer **Remove excluded managed file**, but only after
  explicit approval. An unsafe destination is not resolvable by a blind
  overwrite. Test that a canceled conflict leaves the game file unchanged.
- **Staging recovery:** selecting a staging folder or refreshing Library can
  recover untracked version folders. Existing catalog entries get a
  `moonpool.json` sidecar; legacy payloads are inferred when possible.
  Recovery must stage only and must not deploy, modify unrelated folders,
  or recreate missing external source paths. Use disposable fixtures.
- **Bulk and retry behavior:** test two mods with one failure; the other
  should continue for supported bulk actions. `Retry Selected` should not
  reapply successful mods. A failed post-stage deployment can leave an
  update staged; do not report the update as deployed. `Enable All` and
  `Disable All` have different scopes and confirmation behavior.
- **Profile switching:** profiles share staged versions but have separate
  selected/enabled versions and may use separate game folders or runners.
  Switching can disable the previous profile's mods before applying the new
  profile's selections. Assert that a cancellation leaves the current
  profile unchanged and that a failed switch rolls back completed actions.
- **Activity and diagnostics:** known source failures such as browser
  challenges or 403/429/503 should not generate repeated automatic alerts;
  explicit source checks can still show details. Distinguish successful
  history from saved errors; clearing one error must preserve the others.
- **Updates and launches:** an open launcher is not proof the game is
  running. The configured runner or auto-detected known launcher determines
  that state. Launch should warn for staged mods or deployed dependency
  issues and be blocked while deployments, rollback, staging, profile
  switching, or config operations are active, including another window.
  Use a fake backend; do not launch the real game just to assert a button.

## Mod configuration editor

1. In **Library**, locate the correct mod and click its row action **Mod
   settings** (accessible name: `Mod settings`). The dialog title is
   `Mod settings: <name>`. It is disabled when no configuration was detected;
   if so, inspect **Edit** and the file's **Config** checkbox instead. That
   flag is for the selected staged version and should only be changed with
   authorization. VISE runtime data under `scripts/.data/` is not linked as
   mod configuration.
2. Wait for **Looking for configuration…** to finish. Read **Configuration
   file** (accessible name: `Configuration file`) and select the desired
   path. If several files exist, **Set as primary configuration** makes that
   file the initial selection next time; **Clear primary configuration**
   restores default order. The toggle **Automatically merge new defaults on
   deployment** is a per-mod opt-in, not a save button. It should not be
   enabled merely to inspect a file.
3. Read the game-relative path and labels: **Existing game file**, **Not yet
   in game folder**, **Verified default available**, or **No verified default
   available**. The textbox is named **Configuration text**. It is editable
   for an existing game file when the mod is deployed and the game folder is
   available. Before deployment it can show a staged default read-only; do
   not interpret a visible default as an editable live file. The editor
   supports UTF-8 text up to 1 MB; syntax colors cover INI/CFG, JSON, TOML,
   YAML and XML. Unknown text remains plain. It is text-only, not a settings
   form: use the text field, not a guessed key/value widget.
4. To change a live configuration, first obtain authorization and preserve
   the affected file as described above. Edit `Configuration text` and click
   **Save configuration** once. It is disabled when there is no change.
   `Configuration saved.` is the success signal; reopen or reread the file
   to confirm. An external edit can produce a stale-hash error; stop and
   compare rather than overwriting it. Closing the dialog or switching files
   with unsaved changes prompts **Discard unsaved configuration changes?**.
   Choose **Cancel** to keep editing, or approve discarding only if intended.
5. **Restore defaults** requires a verified default and is not the same as
   **Merge new defaults**. It presents **Confirm restore** and **Cancel**;
   it replaces the game configuration and keeps a backup in staging. Use it
   only when the user explicitly requests replacing the saved configuration
   with defaults. Inspect the warning before confirming.
6. **Merge new defaults** is enabled when a merge is available or a merge
   issue needs an explicit decision, and is disabled for unsaved edits.
   For supported INI/CFG text and JSON, **Keep my values** carries existing
   values into the new template while preserving its layout/comments; a
   preview highlights only new settings and values, not copied values.
   **Use new defaults instead** explicitly replaces saved values; **Confirm
   replace** applies that choice, while **Confirm merge** applies **Keep my
   values**. For unsupported formats (for example TOML/YAML/XML) or an unsafe
   configuration, a merge issue may require manual review or explicit
   replacement; do not click through it merely to make a test pass.
7. **Previous backups** opens **Previous configuration backups**. Select an
   entry labeled by date, version and size; read the preview and then choose
   **Restore this backup** followed by **Confirm restore**. The preview is
   read-only; the restore is not. Backups can span versions; select the
   intended entry rather than assuming the first is correct. `No earlier
   backups were found for this configuration.` is not an error to retry.
8. For feature validation, assert that no file, unreadable text, disabled
   controls, unsaved edits, a stale hash, and an unavailable default or
   backup are handled without a write. On a disposable fixture, assert that
   exact text and formatting are preserved, a backup is created before
   replacement, and the chosen merge/restore action produces the expected
   text. Do not assume the fake browser backend proves a filesystem result.

### Configuration data and negative cases

| Fixture | Expected behavior |
| --- | --- |
| INI/CFG with comments, a duplicate key, or an old setting absent from the template | The new template's comments and order remain; saved values carry over; old INI keys are preserved in a labeled section. Use a disposable file and compare exact output. |
| JSON nested values | Existing values are transferred recursively; the new template's key order remains; copied values are not listed as new settings. |
| TOML, YAML or XML | The file remains text-editable, but automatic merge is unsupported; inspect the manual-review message and do not assume a merge should succeed. |
| No config file, missing game path, or non-deployed mod | The dialog explains why editing is unavailable; `Configuration text` is disabled when appropriate; a verified staged default may still be shown read-only. |
| External edit between inspection and save | A stale hash must produce an error and leave the external change intact; reread/compare before asking for another action. |
| No verified default or no backup | Restore/merge controls are disabled or explain why; `No earlier backups were found` is not a retry signal. |
| Unsaved text | Closing or switching files prompts to discard; cancel preserves the draft. Do not silently discard to navigate away. |
| Backup across versions | The backup selector identifies timestamp, version and size; preview must not mutate; restoring requires explicit confirmation and creates a backup of the current file. |
| Unsafe merge | The UI can offer **Use new defaults instead** when it cannot preserve values safely; do not choose it without explicit approval. |

The preview has **New settings** with **Setting** and **New value**
columns when supported; `No new settings` does not mean the template is
identical. A full diff can expose `Configuration diff`, `Show all lines`,
and `Show changes only`; `No differences.` is a valid result, not an error.
Use these to verify that copied values and formatting are not falsely
reported as added settings.

## MCP test recipes

These are procedure recipes, not invented MCP tool names. Discover the
available browser/desktop tools and map each step to their actual schemas.

### Browser: focused feature run

1. Start `npm run dev` from the Moonpool repository if it is not already
   running. Open `http://localhost:1420/` through an MCP browser with
   Playwright access. The automated runner uses port `1430` instead.
2. Load `tests/ModManager.Tests/ui/mock-backend.js` and
   `tests/ModManager.Tests/ui/workflows.js` as documented in
   [DEVELOPMENT.md](../../DEVELOPMENT.md#testing). Inject the mock before
   application startup, not after Moonpool has already opened real IPC.
3. Use `npm run test:ui -- "part of a workflow name"` for a focused run;
   use `npm run test:ui` for the entire workflow set. The runner starts its
   own Vite server and Microsoft Edge. Do not modify source files during a
   run: Vite reloads the page and can invalidate in-flight assertions.
4. For an ad-hoc feature not covered by a workflow, identify the view,
   inspect its current controls, then assert a visible result and the
   relevant fake backend call if useful. Do not inspect `window.__MOCK__`
   in the live app and assume it is present; it exists only for the test
   backend. Do not write a test that only checks a constant or label when
   the requirement is an actual file or state change.

### Native: isolated filesystem test

1. Build using `npm run tauri -- build --debug --no-bundle --config
   '{"identifier":"moonpoolmodmanager.uitest"}'`. The separate identifier
   protects the live catalog. Open that build, not the installed portable
   Moonpool executable.
2. Configure disposable staging and game folders through the app. Keep them
   separate; neither may contain the other. Use a fixture mod ID and a
   disposable version. For a test that requires a known existing destination,
   create that fixture file in the disposable game folder, not in the real
   runner.
3. Stage the fixture; assert status **Staged** and exact game-relative
   destinations. If authorized for the isolated fixture, deploy and assert
   status **Deployed**; verify the files and their hashes. Check that an
   unowned conflict is not overwritten unless explicitly resolved in that
   disposable test.
4. For rollback, disable or file review, assert the resulting file presence,
   content and ownership, not just a toast. If checking hard links, copy
   fallback or symlinks, inspect the filesystem mode in the disposable
   fixture only. Do not use production mod data for this verification.

### Live: read-only diagnostic or approved mutation

1. For read-only diagnostics, inspect the active profile, intended mod ID,
   version, status and errors, without clearing history or changing settings.
   Capture only relevant information; do not publish private paths or
   unrelated mods unless needed to diagnose the user-requested issue.
2. For a mutation, obtain approval for the exact scope and perform the backup
   procedure above before acting. Verify the backup's path, nonzero size and
   matching content/hash. If a native dialog is needed to select the backup
   destination, use that dialog; do not assume direct filesystem access.
3. Perform one action at a time. Wait for busy indicators to clear; read
   Library/Activity and affected files if authorized. A dialog or toast can
   disappear; that is not a substitute for observing the final state.
4. If a recovery is needed, ask before restoring and use the supported
   Moonpool flow. Report the backup location to the user without sharing
   backup contents; stop if a recovery cannot be verified.

### Suggested result format

Report the feature and target, surface (fake browser, isolated native, or
live), observed outcome, and any limits. For live work, also report the
approved scope, verified backups, and whether the current state is staged,
deployed, disabled, or unchanged. Example:

```text
Feature: <name>
Surface: <fake browser / isolated native / live read-only / live approved>
Target: <mod ID, version, profile, or UI fixture>
Expected: <observable result>
Observed: <actual result, including failures>
Backups: <not needed / verified before mutation / unavailable; action stopped>
Remaining: <none / exact blocker / user decision needed>
```

## Common operations

Look up the available MCP tool descriptions; match them to the intent below
and use their actual argument names and types. The native command names are
reference labels for recognizing equivalent tools, not calls to make through
MCP. In the UI, most actions are in **Library**; importing starts in **Add Mod**.

| Intent | Moonpool UI / native reference | Procedure and result |
| --- | --- | --- |
| Check the environment | Settings > Folders / `get_settings`; Settings > Profiles / `get_profiles` | Read the staging folder, game folder and active profile. Do not change them without authorization. |
| List installed or staged mods | Library / `list_mods` | Search by exact ID first, then display name if unique. Record `id`, `version`, and `status`. `staged` is not deployed; `enabled` is displayed as **Deployed**; `disabled` retains staged versions. |
| List versions | Row > Versions / `get_versions(modId)` | Use the exact ID and intended version. Do not assume the most recent staged version is deployed. |
| Inspect a local artifact | Add Mod > Archive / Local folder / Standalone file; `Choose archive`, `Choose folder`, or `Choose file` / `classify_import_path(path)`, `inspect_import(path, source)` | `source` is `archive`, `folder`, or `standalone`. Use a path visible to Moonpool. The inspection token and decisions must be retained for staging. **Import downloaded file** is also available after checking a Git repository or mod page. |
| Stage a mod | Add Mod > Stage mod / `stage_import(request)` | Verify ID, display name, version, destinations and exclusions. Reuse an existing mod ID for an update. For native `.asi`, `plugins/` is suggested; for generic `.dll`, `mods/` is suggested. Keep explicit metadata and intentional destinations; do not stage without review. |
| Plan a deployment | Row > Deploy or Enable / `plan_deployment(modId, version)` | Inspect files, conflicts and dependency warnings before applying. If the MCP operation combines planning and applying, check whether it exposes conflicts or requires explicit confirmation; otherwise use the UI review. |
| Deploy or enable | Row > Deploy / Enable / `apply_deployment(request)` | Apply only the chosen mod and version after approval. `request` contains `modId`, `version`, and `resolutions`. Leave `resolutions` empty when there are no conflicts. A prior staged mod is not automatically enabled. |
| Verify | Library > Verify (accessible name: Verify Files) / `verify_deployments()` | Recheck after deploying or enabling. The result is keyed by mod ID; an empty list means no issues for that mod. Verify again if a failed operation was retried. |
| Disable | Row > Disable / `disable_mod(modId, keepEdits)` | Ask first. Default to `keepEdits=false`; do not preserve edits without explicit direction. Staged versions remain. |
| Check for updates | Row update action or Library > Check All (accessible name: Check All Updates) / `check_mod_updates(modId)`, `list_mod_releases(modId, includePrereleases)` | An update check is read-only. Do not stage or deploy just because an update exists. Disabled mods can also be checked. |
| Inspect or open staging | Row > Open staged folder / `open_mod_folder(modId, version, source)` | `source=false` opens the staged payload; `source=true` opens the source folder for a folder mod. Inspect but do not edit immutable staging. |
| Resolve conflicts | Library > Review conflicts and dependencies / `get_ownership_conflicts()` | Show affected destinations and owners. Never overwrite an unowned destination or another mod's file, or an edited managed file, without a specific user decision. A plan may expose `backup_replace`, `skip`, `keep`, or `remove_excluded`; use only the approved action and observed hash. |
| Diagnose failures | Activity / `get_history(modId)`, `get_errors()`; Settings > Troubleshooting > Open logs folder / `open_logs()` | Read the operation's error and affected mod/version. Report failures and partial results; never treat an error as a successful action. |
| Roll back | Row > Versions / `rollback_candidates(modId)`, `rollback_mods(modId, confirm)` | Only use a candidate returned by Moonpool, after approval. Confirm the previous version and that rollback is possible. |

## Staging and deployment workflow

1. Confirm the project path, build/package command, target mod ID and version.
   If no mod is registered yet, confirm the intended ID and name from project
   metadata or the user; do not create a duplicate by guessing.
2. Build/package locally only when requested or when project instructions call
   for it. Report the exact artifact or folder path. Do not modify or
   repackage an existing staged version.
3. Inspect the artifact through Moonpool. For an existing mod, preserve earlier
   destinations, exclusions and dependencies unless a review or user instruction
   explicitly changes them. Review new runtime files and changed metadata.
4. Stage and verify that the requested mod ID and version are present in the
   catalog. If the user only requested staging or a build, stop there and
   report it as **staged, not deployed**.
5. If deployment is authorized, plan it, surface conflicts and dependency
   warnings, apply only after resolving any blocking conflict with the user,
   and verify the deployed files. Report the mod ID, version, profile, and
   whether staging and deployment actually completed.

## If only MCP desktop/UI automation is available

Use this as a practical procedure, not as a list of assumed MCP tool names.
Discover the tools for your session and read their schemas before using them.
Do not assume the desktop, window, or file picker is already connected.

### 1. Connect and inspect the window

1. Use the MCP tool that lists windows or applications. Find **Moonpool Mod
   Manager** by title; if several windows are available, inspect the visible
   title and select the intended instance. Do not start a second instance.
   If Moonpool is not running, ask the user to open it unless they explicitly
   authorized launching it. If the MCP connection, desktop permission, or
   window is unavailable, report that rather than bypassing it.
2. Capture the current accessibility tree, UI snapshot, or screenshot. Prefer
   accessible names and roles to coordinates; if only screenshots are
   available, inspect the current window, use a fresh screenshot before
   clicking, and do not use hard-coded coordinates. If the MCP tool requires
   focusing the window, bring it forward only when permitted; do not steal
   focus from a user interacting with it.
3. Identify an existing dialog, open picker, progress indicator, or error
   before navigating. If a modal is open, work in it or close it only when
   appropriate; do not click behind it. `Close`, `Cancel`, or `Escape` can
   dismiss a review dialog when no operation is in progress. Do not cancel a
   running operation or an unfamiliar native confirmation.
4. Use the left navigation: **Library**, **Add Mod**, **Activity**, or
   **Settings**. The active profile is shown as **Deployment profile** in the
   sidebar when there is more than one; otherwise inspect **Settings >
   Profiles** if the intended profile matters. In **Settings > Folders**,
   `Staging folder` and `Game folder` are readable; do not click **Save
   Folders** just to inspect them.
5. Re-read the UI after navigation or mutation. Wait for controls to become
   enabled and for the expected result to appear; do not infer success from a
   click, an unchanged screenshot, or an operation that is still busy.

### 2. Locate a mod without affecting other mods

1. In **Library**, focus **Search mods** and enter the exact mod ID when known,
   or a unique display name. The Library matches both. Clear an earlier search
   first. If the `Filter mods` select is not **All mods**, reset it to **All
   mods** so a disabled or staged entry is not hidden. The `Sort mods` select
   is not a filter.
2. Read the matching row's **Mod**, **Version**, **Source**, and **Status**.
   Status is displayed as **Deployed** (enabled), **Staged**, or **Disabled**.
   The mod ID is available as the Mod cell's title/tooltip; if the name is
   ambiguous and the ID cannot be read, open that row's **Edit** action,
   inspect **Mod ID** without changing it, and close the dialog. Do not save
   just to inspect. Do not choose a similarly named mod based on order alone.
3. Row actions are icon-only; use their accessible labels or hover to read
   their tooltip: **Edit**, **Mod settings**, **Versions**, **Open staged
   folder**, **Disable**, **Remove**, and (for disabled mods) **Enable**.
   Staged mods offer **Deploy**. Folder mods also offer **Open source folder**
   next to the name. If actions are offscreen, scroll the Library table
   horizontally, not the entire window; the table can show a scroll hint.
4. The row checkbox (for example, `Select <mod name>`) and clicking a row
   select it for bulk actions; that is not a deployment. Bulk toolbar actions
   can change to **Update Selected**, **Deploy Selected**, **Enable Selected**,
   **Disable Selected**, or **Remove Selected**. Use **Clear selection** if
   earlier selections remain, and avoid `Select all visible mods` unless bulk
   work was explicitly requested. The global **Deploy All**, **Disable All**,
   and **Verify** controls are different from a single row action.

### 3. Inspect and stage a local build

1. Open **Add Mod**. For a local artifact, choose **Archive** for `.zip`,
   `.vmod`, `.7z`, or `.rar`; choose **Local folder** for an unpacked or
   watched source folder; choose **Standalone file** for `.asi` or `.dll`.
   These are source cards; select the intended card, then click **Choose
   archive**, **Choose folder**, or **Choose file**. If the staging folder is
   missing, the action is disabled; report that and ask for setup.
2. The picker is a native OS dialog outside Moonpool's webview. If the MCP
   tool can interact with it, select or enter the exact absolute path that is
   visible to the machine running Moonpool, then accept with the picker’s
   `Open` or `Select Folder` button. Do not drag into the wrong window, use a
   path from another machine, or assume the agent's workspace path is mounted
   there. If the picker is inaccessible, ask the user to select the path; do
   not work around it by copying to the game directory.
3. Wait for **Review `<artifact>`**. Verify **Mod ID**, **Display name**, and
   **Version**. For an existing mod, use **Use existing mod** when Moonpool
   offers it and confirm that the ID matches the intended row. If it says
   `that mod ID and version are already staged`, do not change the version
   label just to bypass it; report the duplicate and ask whether to inspect
   that version or stage a different one.
4. In **Game Destinations**, verify runtime paths. For a file, look for
   `Destination for <archive-relative path>` and **Use Suggested** if that
   suggestion is approved or explicitly intended. Native `.asi` suggestions
   normally use `plugins/`; generic `.dll` suggestions normally use `mods/`.
   Preserve explicit manifest destinations and prior choices. **Exclude**
   and **Config** are separate controls; do not toggle either just to clear a
   warning. Use **Show excluded files** or **Show automatically excluded
   files** only to inspect hidden items, not to include them by default.
5. Review **Dependencies (Optional)** and any metadata warnings or changed
   decisions. If the review offers optional compatibility assets, select only
   those the user requested or explicitly approved. Do not assume optional
   files or dependencies are required.
6. Click **Stage mod** once and wait for a result. **Staging...** means it is
   still running. Successful staging shows `Staged <name> <version>. It has not
   been deployed.` and **View Library**. Do not click **Deploy** in that
   notice unless deployment was authorized. If an error appears, read it
   before retrying; an ambiguous or timed-out operation should be checked in
   Library and Activity first rather than repeated.

### 4. Deploy, enable, verify, or disable

1. For a staged mod, use its row's **Deploy** action. For a disabled mod,
   use **Enable**. For a particular older version, open **Versions**, select
   **Staged version**, confirm the version and status, then choose **Deploy
   selected version**. These actions can apply immediately when there is no
   conflict; do not click merely to inspect a plan unless deployment is
   authorized. `Deploy` and `Enable` are distinct from row selection.
2. If a review opens, read **Deployment review: `<name>` `<version>`** or
   **Enable review: `<name>` `<version>`**. The dialog says no game files
   change until **Apply**. Inspect every listed destination and warning.
   Warnings about missing or incompatible dependencies do not block
   deployment, but report them; do not silently deploy another mod as a
   prerequisite without authorization.
3. For a blocking conflict, inspect the owner and the game-relative path.
   `Resolution for <destination>` is the per-file select. For overlapping
   mods, the group may offer **Use `<owner>` for all** or **Use `<current
   mod>` for all**; these are ownership decisions, not harmless filters.
   Ask for a specific decision before overwriting an unowned destination,
   another mod's file, or an edited managed file. If the user only approved
   deployment, that is not approval to overwrite. **Cancel** is safe when no
   operation is in progress.
4. After any required decisions are approved, use **Apply deployment** or
   **Enable mod** once and wait. `Applying...` is not completion. A success
   notice can say `Applied <name> <version>` or `Enabled <name> <version>`.
   `already applied; no files changed` is also a successful outcome, not a
   reason to retry. Recheck Library status and use **Verify** (accessible name
   **Verify Files**) when available. An empty per-mod verification result
   means no differences were found; if a warning remains, report it.
5. An individual row's **Disable** can act immediately without a confirmation
   dialog; obtain approval before clicking it. The bulk **Disable All** or
   **Disable Selected** opens a dialog showing the scope and a confirmation
   button such as **Disable 1 Mod(s)**. Leave **Keep edited game files and
   back them up** unchecked unless explicitly approved. Disabling retains
   staged versions; do not use **Remove** to disable.

### 5. Diagnose, retry safely, and report

- In **Activity**, read **Errors** for the latest message and affected mod.
  Expand **Details & possible fixes** when needed. **Filter history by mod**
  filters **Profile History**, not the Errors list. Do not click **Clear** or
  **Clear errors** during diagnosis; that clears recorded evidence, not the
  underlying failure. **Settings > Troubleshooting > Open logs folder** may open the
  local log folder; only read or share information relevant to the failure.
- If a changed or missing staged file is reported, the row may offer **Review
  deployed changes** or **Versions > Review / reset staging**. Read the
  reported paths and hashes. **Reset staging files** can restore matching
  known-good copies, but is not a manual edit or a game-file overwrite;
  ask before resetting if the user did not authorize it. If no matching copy
  is available, report that and ask for a known-good import.
- For rollback, open **Versions** and inspect **Roll back to previous**. It
  is disabled when Moonpool has no previous successful deployment. Read the
  candidate and the native confirmation before accepting; this is a separate
  approval boundary, not an automatic reaction to a failed deployment.
- After a timeout or an ambiguous result, re-open Library or Activity and
  inspect the ID, version and status before retrying. If a modal remains busy
  or an operation is in progress, wait; do not send repeated clicks.
- Summarize exactly what happened: target mod ID/name, version, active
  profile, whether it was staged, deployed/enabled, verified, or left
  unchanged, and any remaining conflict or error. Do not report a
  `Staged` row as deployed or a click as verification.

### 6. Read-only checks and focused diagnostics

- In Library, inspect badges and icon actions by their accessible label.
  **Deployment files differ**, **Dependency Issue**, **Overlapping file
  ownership**, **Update Available**, **New configuration defaults**,
  **Update check failed**, and **Source folder unavailable** are distinct
  indicators. Hover or keyboard-focus one to read its detail. Do not assume
  an update badge means deployment is already in progress.
- **Review conflicts and dependencies** opens **Conflicts & Dependencies**.
  The **Overlapping file ownership** section shows each destination and
  current owner. **Dependency issues** shows each affected mod, warning,
  and suggestions. **Resolved conflicts** is collapsed when present.
  Read-only inspection ends there; **Use `<suggested ID>`**, **Deploy
  `<dependency>`**, and **Edit dependencies for `<mod>`** are mutations.
- In **Settings > Backup & restore**, **Export Catalog** opens a native
  save dialog, defaulting to `moonpool-catalog.sqlite3`. **Export
  Configuration** is separate and defaults to `moonpool-config.json`.
  **Export mod list** defaults to `moonpool-mods.json`. Do not confuse
  these with **Import Catalog**, **Import Configuration**, or **Import mod
  list**. The import actions are not equivalent: configuration import
  reports missing items and never deploys; a mod-list import only compares.
- The native catalog restore asks to replace the database and says to
  restart Moonpool before using it. Do not accept that prompt simply to
  inspect the backup; restore only when specifically approved. It does not
  import or move staged payloads and archives.
- In **Activity**, **Clear** is per error and **Clear errors** is global.
  Both change saved evidence, not the underlying problem. **Filter history
  by mod** only changes **Profile History**, not the Errors list. **Details
  & possible fixes** is a read-only expansion.
- In **Settings > Troubleshooting**, **Open logs folder** opens the
  application log location. In an error notice, **Copy error** should copy
  the full message even when the on-screen notice is summarized; **Details**
  expands a long notice. Do not share log contents or private paths without
  checking relevance.

### 7. Updating a mod without accidentally deploying unrelated work

1. Use the intended mod's row action **Update to `<tag>`**, or open
   **Edit > Review releases** if several releases/assets should be inspected.
   `Release version` selects a release; **Include prereleases** is a separate
   opt-in. `Download & Review` is the primary action for an asset; `Import
   downloaded file` is the manual alternative.
2. A single supported asset can be used directly. For multiple assets, inspect
   the names and select the intended Windows/generic asset. An explicit
   choice can be remembered across releases; do not select a Linux asset
   just because it is listed by another source. The UI hides explicit Linux
   assets from the supported selection.
3. For a folder mod, **Review source changes** shows changed/added/removed
   paths. Known changes can reuse earlier decisions; new runtime paths or
   removed runtime paths still need review. Do not change a source folder
   manually to bypass the review.
4. **Update All** / **Update Selected** opens a dialog showing each target
   and its version transition. **Select all updates** is broader than a
   single target; use it only when authorized. **Update N Mod(s)** stages
   chosen updates. An already deployed mod may be automatically applied when
   safe; a staged or disabled mod stays staged. If a target fails, read its
   **Review** action and do not treat the other successful targets as failed.
5. Recheck the exact mod ID, version and status in Library after completion.
   A staged update is not proof of deployment. If a conflict remains staged,
   report it; do not click **Deploy All** to get past it.

### 8. Native/desktop interaction pitfalls

- Scope an action to the intended row or modal before clicking. **Add Mod**
  exists both in navigation and in the top bar; Discovery also has an
  **Add Mod** button for each listing. `button` role plus exact name and
  row/dialog scope is safer than a global first match.
- The Library's row actions are icon-only; use accessible names or hover
  tooltips, not inferred icon meaning. The toolbar's **Verify** has
  accessible name **Verify Files**; **Check All** has accessible name
  **Check All Updates**. Do not confuse these with a row's update action.
- The app is a Tauri desktop webview. Web tools can control a browser test
  page; they cannot automatically control the installed native app. Native
  file pickers and confirmations are separate OS dialogs. A native tool
  must be able to reach the intended machine/window; a failed native
  connection is not a reason to mutate files directly.
- Respect keyboard focus and scroll containers. The import file list and
  edit destinations have inner scroll areas; the Library table can scroll
  horizontally, and modals can scroll vertically. Scroll the relevant
  container rather than assuming an offscreen control is absent.
- `Staging...`, `Applying...`, `Updating...`, `Verifying...`, `Saving...`,
  `Disabling mods…`, and `Mod operations...` signal an active operation.
  Wait for the expected state or error; repeated clicks can duplicate
  requests or select a new action after a dialog closes.
- Success notices can disappear after eight seconds or on navigation;
  errors stay until dismissed or a retry succeeds. Reopen Library/Activity
  if a toast is gone. Do not infer success from a disappearing notice.
- Avoid launching external URLs, opening a mod page, or downloading a
  third-party asset unless the user requested it or it is a known fixture.
  Moonpool does not endorse or guarantee the safety of third-party mods.

## If Moonpool is unavailable

Say which action could not be completed and why. If a local build succeeded,
report its output path as a candidate for import; do not present it as staged
or deployed. Ask the user to open Moonpool, connect the integration, or perform
the remaining action. Do not silently substitute direct filesystem writes.

For application behavior and safety rules, see the
[mod management guide](../mods.md) and [settings guide](../settings.md).
