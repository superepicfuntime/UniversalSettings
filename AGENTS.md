# Agent guide

## Workflow

Read [DEVELOPMENT.md](DEVELOPMENT.md) for setup, architecture, build commands,
and validation. The [adapter guide](docs/ADAPTERS.md) and
[event protocol](docs/PROTOCOL.md) own their respective technical details.
Use [TODO.md](TODO.md) for open work and [CHANGELOG.md](CHANGELOG.md) for
feature history; do not infer publication status from the manifest version.
- Follow [Moonpool Mod Manager instructions](docs/MOONPOOL.md) for staging,
  deploying, or switching test versions when explicitly authorized.

## Deployment

- Do not deploy, install, copy, or overwrite files in any game, runner, or
  external mod directory. Deployment is handled externally.
- Do not treat a supplied deployment path or a request to build as permission
  to deploy. Even if a path is provided, stop after preparing and validating
  the local project output.
- Do not modify installed mods, runner configuration, or backups as part of
  implementation or validation. Keep generated output inside the project unless
  explicitly asked to prepare it elsewhere.

## Editing rules

- After an edit, verify that it changed the intended lines. If a patch
  returns an empty diff or the same patch is attempted twice, stop and report
  the mismatch; do not retry identical patches or treat "Modified" alone as
  proof of success.
- Follow the existing C++ and Luau conventions in neighboring files. Do not
  rename established folders or public event names without an explicit request.
