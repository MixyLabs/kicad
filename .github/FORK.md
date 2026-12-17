# MixyLabs KiCad fork

KiCad 10.0.9 with UI/UX additions. Hard rules:

- **File-format compatible.** Nothing we add may change what is written to
  `.kicad_sch`, `.kicad_pcb`, `.kicad_sym`, `.kicad_mod`, `.kicad_pro` or library
  tables. Stock 10.0.9 must open and save our files byte-for-byte the same.
- **No engine changes.** Router, connectivity, DRC/ERC rule evaluation stay as
  upstream. We add tools, dialogs, panels, actions and preferences on top.
- **Preferences** may add keys to the user settings JSON; stock 10.0.9 shares
  the same config folder and must tolerate (ignore) them.

## Branches

- `mixy/10.0` – main development branch, based on tag `10.0.9`.
  One commit per feature. Backports from upstream `master` use
  `git cherry-pick -x` so the original hash is recorded.

## CI

- `Linux build` – compile check on every push (KiCad's Fedora CI container,
  Blacksmith runner). Run manually with `qa: true` for unit tests.
- `Windows installer` – runs KiCad's official `kicad-win-builder` pinned to the
  commit that built the 10.0.9 release, with only the KiCad source swapped for
  this repo. Manual runs default to the `lite` variant (libraries downloaded at
  install time); pushing a `mixy-*` tag builds the `full` variant, identical in
  layout to the official installer (`kicad-10.0.9-x86_64.exe`). The installer
  is unsigned.
