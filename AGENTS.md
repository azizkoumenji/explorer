# Explorer development

- Preserve the left sidebar and edge-to-edge right viewport. Use GTK 4 and libadwaita control behavior and accessibility APIs.
- Keep unloaded tabs as session records. Use isolated synthetic sessions for tests and measure the model, GTK shell, and Chromium processes independently.
- Keep Chromium probe changes scoped to `engine/`. Keep the exact upstream tag and commit in sync. Preserve renderer sandboxing and Site Isolation in every browser run.
- Use `meson compile -C build` and `meson test -C build --print-errorlogs` for shell changes. Use `dbus-run-session -- python3 scripts/benchmark.py --idle-seconds 1` for layout and virtualization smoke tests.
- Report the verification stage reached for each engine probe and run GNOME Wayland acceptance before changing the selected rendering path.
- Start resumed work with `docs/project-status.md` and the linked issue. Finish scoped changes with decisions, reproducible checks, results, and remaining work in the handoff and GitHub tracker.
