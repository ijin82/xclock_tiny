# Agent Guidelines

## Language Policy
- **All project code, comments, documentation, configuration files, scripts, and commit messages MUST be written exclusively in English.**
- Never write Russian or any other non-English text in source files, comments, desktop entries, build scripts, or repository documentation — **with the sole exception of the isolated UI localization table (`src/i18n.c`)** used for the in-app English/Russian interface language switcher.

## Git & Review Policy
- **Do NOT run `git commit` or `git push` without explicit human review and approval.**
- Always leave changes uncommitted in the working tree (or show a clear diff/summary) so a human developer can review and test them first.

## C, X11 & Build Policy
- Keep the application minimal, fast, and lightweight (~3 MB memory footprint) using standard C and core X11/Fontconfig libraries (`libX11`, `libXft`, `libXext`, `libXrender`, `libfontconfig`); do not introduce heavy GUI toolkits without explicit approval.
- Target **GNOME Wayland (Mutter + XWayland)** as the primary runtime environment while adhering to standard ICCCM/EWMH conventions.
- Prefer event-driven loops (`poll()` / `select()` on file descriptors) over short `usleep()` loops or repeated subprocess spawning.
- Always perform explicit error handling and `NULL` checks (`XOpenDisplay`, `XftFontOpenName`, `popen`, memory/resource allocations) and clean up X11 resources on exit.
- Build with `-Wall -Wextra -O2` (using `pkg-config` where applicable) and verify that compilation succeeds with **zero warnings** before handing changes over for review.
