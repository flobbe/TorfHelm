# CLAUDE.md

LED viking helmet: firmware for XIAO ESP32-C3/-C6 (PlatformIO, `src/`, `include/`) and a web app without a build step (`webapp/`). Requirements are in `ANFORDERUNGEN.md`, the BLE protocol in `PROTOKOLL.md`, the overview in `README.md`.

## Conventions

- Identifiers and comments in code are English; documentation (`ANFORDERUNGEN.md`, `PROTOKOLL.md`) stays German (NF-STIL-1).
- The user writes in German. Reply in German.
- When behavior described in `ANFORDERUNGEN.md` or `PROTOKOLL.md` changes, update the documentation as well.
- The LED mapping is `HORN_MAP` in `src/led_output.cpp`; the LED counts are in `include/config.h` (`N_PHYSICAL`, `N_LOGICAL`).

## Publishing ("veröffentlichen", "deployen", "release")

When the user asks for it, work through these steps in order:

1. **Check what changed:** `git status` and `git diff`. A change counts as a firmware change if it touches `src/`, `include/`, `lib/`, `platformio.ini` or `partitions.csv`.
2. **Only for firmware changes:**
   - Bump `FIRMWARE_VERSION` in `include/config.h` (semver): patch for bug fixes and tuning (e.g. mapping or dimming factors), minor for new features. Ask the user if unsure.
   - If the BLE protocol changed incompatibly, also increase `PROTOCOL_VERSION` and update `PROTOKOLL.md`.
   - Add an entry for the new version at the top of `webapp/changelog.json`: date and one or two short German sentences from the user's point of view (F-APP-19a). Mention anything the user has to do, e.g. rewiring or recreating animations.
   - Build with `pio run` (builds C6 and C3). The build regenerates `webapp/firmware/`. If the build fails, stop and report the error; do not deploy.
3. **Commit:** Stage only the files that belong to the change; for firmware changes include `webapp/firmware/`. Do not commit unrelated files (e.g. `3d/`). The commit message briefly describes what changed and why. For firmware changes, put the new version in the first line, e.g. `firmware 0.5.1: dim horn tips less`. Do not push unless the user asks.
4. **Deploy:** Run `scripts/deploy-lftp.sh` (without `--build`, the firmware is already built). The script uploads `webapp/` via FTPS and reads host, user and password from `deploy.env`.
5. **Report back:** State the new firmware version (if changed), the commit hash and the result of the deploy.

If only the web app changed, skip the version bump and the build. Commit and deploy still happen.
