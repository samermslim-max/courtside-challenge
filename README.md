# Courtside Challenge

A first-person 3D basketball shooting game written in modern C++ with raylib. A complete round contains five free throws followed by five three-point attempts, for a maximum score of 20.

## Controls

- **Shoot:** wait for the moving pointer to reach the rim and turn green, then click the left mouse button.
- **Quick shot:** press `Space` for an immediate centered basket.
- **Fullscreen:** `F11`
- **Volume:** `-` / `+`
- **Menu:** `Esc` from the final-score screen

Mistimed clicks do not consume a shot; wait for the pointer's next green pass.

## Build and run (Windows x64)

Double-click `build.cmd` for the first build, then `run.cmd` to play. From a terminal, use:

```bat
build.cmd -Package
run.cmd
```

The first build downloads a repository-local w64devkit toolchain and raylib 6.0. Nothing is installed system-wide. Subsequent builds use the cached copies. The packaged standalone executable is written to `dist\BasketballGame.exe`.

Use `build.cmd -Clean` for a clean rebuild. The `.cmd` wrappers avoid PowerShell execution-policy problems. Automated gameplay-math tests run after every successful build.

## Technical notes

- Fixed 120 Hz deterministic physics update
- Resolution-independent mouse gesture interpretation
- Procedural court, arena, hoop, net, ball, arms, particles, and generated sound effects
- Local high score saved beside the executable as `basketball_save.txt`
- Offline, single-player, and statically linked
