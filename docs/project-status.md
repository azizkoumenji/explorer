# Explorer project status and handoff

Updated December 4, 2026. Start here when resuming work in a fresh Codex session or worktree. The [product roadmap](roadmap.md) records approved scope and future requests. The [release gates](release-gates.md) record acceptance criteria. GitHub issues track decisions and work in progress.

## Current milestone

Stabilize playback and real-site resize in the native preview, then validate a developer Flatpak. Chromium is pinned to `158.0.8127.107` at `03768130ff041b65ae5b9ec12e4f1902756ffb44`. The optimized executable is `.engine/src/out/ExplorerRelease/content_shell` and uses the GTK module from `build/`. The [release gates](release-gates.md#webpage-fullscreen-and-real-site-performance) contain the measured resize and playback results.

| Work | State at the start of this milestone |
| --- | --- |
| GTK shell and live viewport | Live navigation, tab and Space switching, fullscreen, profile routing, and a fixture shell are runnable. Live promotion for Peek and Little Explore and the wider daily-driver feature set are open. |
| Video and resize | Fullscreen returns the sidebar after the compositor restores geometry. The native frame source recovers short missing-swap stalls. Local 1080p60 and 4K60 resize reached about 37 ms p95 with 10 live tabs out of 10,000. |
| Public YouTube | The signed-out 4K60 clip stopped at 59.92 s, with buffered media ending at 60.001 s. Latest live resize measured 85–89 ms at p95 for matched steps, with 87 ms in standalone. Both YouTube gates are open. |
| Tab load | 60 Hz fixture run kept 10 live tabs. At 10,000 records, loaded-tab and Space switch p95 were 2.38 ms and 44.8 ms. |
| Package and compatibility | Flatpak launcher, installed renderer isolation, DRM, extension store, credential and media-call acceptance, and signed Chromium updates are open. |

1. Run paired playback with a disposable full Chromium browser at the same engine version as a control. Record stream progress, codec, decoder, request status and bytes. [One-minute playback stall](https://github.com/azizkoumenji/explorer/issues/10)
2. Trace real-site resize through Chromium and measure first correctly sized Wayland presentations, including missed resize steps. Run the complete [benchmark suite](benchmark-suite.md) and the loaded-tab workload.
3. Stage a developer Flatpak and verify the engine sandbox, Site Isolation, Wayland, video acceleration, portals, and update behavior. [Packaging](https://github.com/azizkoumenji/explorer/issues/8) · [Privacy and security updates](https://github.com/azizkoumenji/explorer/issues/9)

## Start work

Read [AGENTS.md](../AGENTS.md) and inspect `git status` before making changes. This status describes the development checkout. The live preview and recent test tools are in that checkout, ahead of the published shell baseline. Preserve existing work and keep each issue's changes reviewable. [Live preview tracking](https://github.com/azizkoumenji/explorer/issues/2)

On the GNOME OS development host, use the Debian Distrobox for build tools when needed. The engine build is incremental. Rebuild only the affected shell or engine for a new measurement and record its variant and exact pin.

```sh
EXPLORER_ENGINE_VARIANT=release bash engine/run.sh live
meson compile -C build
meson test -C build --print-errorlogs
dbus-run-session -- python3 scripts/benchmark.py --idle-seconds 1
```

Use disposable profiles and synthetic tab sessions. The controlled lab records Chromium browser, renderer, GPU, and utility processes separately and measures the GTK fixture shell independently. For real sites use the same viewport, refresh rate, hardware, and workloads in each paired run. Preserve sandboxing and Site Isolation.

## Developer Flatpak

The developer bundle packages the optimized engine and the GTK module for GNOME Platform 51 on x86-64. Zypak starts Chromium's zygote through the Flatpak portal. The installed test delivered a native click to a page, ran a script in a cross-site iframe, and observed three renderers with nested PID namespaces, seccomp filtering, and `NoNewPrivs`. The browser had `--site-per-process` and closed with exit status zero. This test used an isolated Flatpak installation. Its report is `build/verification-2026-12-04/flatpak-input/result.json`. [Packaging tracking](https://github.com/azizkoumenji/explorer/issues/8)

Build [Zypak v2025.09](https://github.com/refi64/zypak/releases/tag/v2025.09) at `693a71c5ffa80ec9c9ce2ae03b1ccc493c698e53` with its submodules in the development container. Build dependencies include a C++20 compiler, pkg-config, libdbus and libsystemd development files. Use an empty helper prefix. Then run the packaging command from the GNOME host with Flatpak and the optimized Explorer build available.

```sh
make -C /path/to/zypak -j2 FLATPAK_DEST=/absolute/path/to/helper install
bash engine/package-flatpak.sh /absolute/path/to/helper /path/to/zypak
```

The command prints the bundle path. The December 4 build from this recipe installed successfully, played a local 4K sample for 2.12 seconds with 1 drop in 133 frames, and received ScreenCast portal version 5. The local bundle is `build/explorer-flatpak.VBeS4PJj/Explorer-development.flatpak`. The packaging tracker covers installed decoder verification, functional screen sharing and release app metadata. Signed update verification is tracked separately. [Privacy and security updates](https://github.com/azizkoumenji/explorer/issues/9)

## Work log

- December 3–4, 2026. Native Wayland became the live path after the capture and native comparison. The native path passed fractional scaling, input, reload, context menu, and fullscreen fixtures. The optimized Speedometer 3.1 median was 19.5 against 19.3 in pinned standalone. [Rendering probes](https://github.com/azizkoumenji/explorer/issues/1) · [Playback and resize progress](https://github.com/azizkoumenji/explorer/issues/3#issuecomment-7421153946)
- December 4, 2026. Recovered the approved product scope and five-site benchmark matrix from the development conversation. Added the new feature requests to the roadmap and began the signed-out playback, real-site and web-score comparison, and Flatpak dependency checks. [Future feature requests](https://github.com/azizkoumenji/explorer/issues/11)
- December 4, 2026. The first clip stopped at 59.92 seconds in Explorer, Content Shell, and the exact-version Chrome for Testing control. Explorer's media requests returned repeated 124-byte HTTP 200 responses near the stall. The compact report is `build/verification-2026-12-04/playback-2160.json`. The Chrome for Testing binary is a disposable diagnostic dependency. [Playback investigation](https://github.com/azizkoumenji/explorer/issues/10)
- December 4, 2026. The refreshed 165 Hz pair measured 19.8 in Explorer and 19.4 in standalone for Speedometer 3.1, and 164.76 fps and 164.90 fps respectively for 1,000-fish Aquarium. The report is `build/verification-2026-12-04/web-speedometer-aquarium.json`. [Performance tracking](https://github.com/azizkoumenji/explorer/issues/3)
- December 4, 2026. The matched JetStream 3.0 pair scored 205.50 in Explorer and 203.65 in standalone. MotionMark 1.3.2 completed at 731.97 and 800.19. Each MotionMark run restarted its GPU process after an EGL error. The scores are diagnostic. Both pairs used a focused 930×800 viewport. The report is `build/verification-2026-12-04/web-jetstream-motionmark.json`. [Performance tracking](https://github.com/azizkoumenji/explorer/issues/3)
- December 4, 2026. The canonical WebXPRT 5 page completed all seven workloads in both modes. Explorer scored 72 and standalone scored 74, with one GPU process restart each. Treat both scores as diagnostic. The report is `build/verification-2026-12-04/web-webxprt.json`. [Performance tracking](https://github.com/azizkoumenji/explorer/issues/3)
- December 4, 2026. A second signed-out clip at 1080p reset in all three browser variants after the last progress samples at 42–45 seconds. Each buffer reached 60.001 seconds, and each delivery summary recorded ten 124-byte HTTP 200 media responses. The reason remains open. See `build/verification-2026-12-04/playback-1080-alternate.json`. [Playback investigation](https://github.com/azizkoumenji/explorer/issues/10#issuecomment-7423395538)
- December 4, 2026. The 4K60 playing and paused drag trials retained all ten live tabs in Explorer. The GTK viewport updated within 3 ms of GNOME configure at p95. Explorer met the 50 ms correctly sized presentation deadline on 5 of 24 playing steps and 0 of 24 paused steps. The longer delay falls between the viewport update and the page's resize event. See `build/verification-2026-12-04/playing-paused-resize.json` and `resize-configure-timings.json` in that directory. [Resize results and method](release-gates.md#webpage-fullscreen-and-real-site-performance)
- December 4, 2026. The mixed-site run retained ten live pages. Google Earth orbited and zoomed, and Reddit scrolled, opened an article and returned to the feed. Loaded-tab and Space switch p95 were 3.87 ms and 56.42 ms. The YouTube counters increased by 123 drops over 626 frames while switching away and back. The report is `build/verification-2026-12-04/mixed-sites.json`. [Real-site results](https://github.com/azizkoumenji/explorer/issues/3#issuecomment-7423670279)
- December 4, 2026. A local 4K60 VP9 trial stopped near 118 seconds in both Explorer and standalone with a GPU context loss and decode error. The browser had media buffered beyond the stopping point. Compare unmodified Chromium for this local workload and trace GPU resource use before changing engine integration. [GPU stability](https://github.com/azizkoumenji/explorer/issues/13)
- December 4, 2026. Meson compilation and its test passed. The Debian Distrobox's Weston smoke test realized 205 rows at both 1,000 and 10,000 records and measured 4.66 MiB of shell PSS growth. See `build/verification-2026-12-04/shell-smoke-debian.log`.

## Next unfinished work

1. Compare the local 4K stability failure with an unmodified full Chromium browser at the same pin. After resolving the GPU process restarts, repeat sustained playback, MotionMark, and WebXPRT. [GPU stability](https://github.com/azizkoumenji/explorer/issues/13)
2. Reduce the interval between viewport update and matching page layout or presentation. Re-run the full playing and paused resize gate and keep counting missed steps. [Performance tracking](https://github.com/azizkoumenji/explorer/issues/3)
3. Establish why the public YouTube media responses stay small across the signed-out controls. Continue the three-minute public playback gate. [YouTube delivery](https://github.com/azizkoumenji/explorer/issues/10)
4. Verify installed hardware video decoding, sustained playback, fullscreen, capture and sharing. Complete app metadata and signed updates before calling the Flatpak ready for everyday use. [Packaging](https://github.com/azizkoumenji/explorer/issues/8) · [Security updates](https://github.com/azizkoumenji/explorer/issues/9)

At the end of each scoped change, update the issue and add a dated entry with the decision, changed areas, verification commands and results, and the next unfinished step. Store durable criteria here or in the release gates. Keep large generated logs and test profiles in ignored build output and summarize the evidence in GitHub. Keep credentials and personal browser data out of shared artifacts.
