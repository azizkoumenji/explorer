# Explorer release gates

The two Linux Wayland probes evaluate GTK-owned DMA-BUF import and a Chromium-owned subsurface within a GTK window. Measure the same local Chromium fixture for both. Verify whole-page rendering, resize, fractional scale, keyboard and pointer focus, IME input, overlay coverage, and buffer or surface teardown. Record the upstream files changed by each path. Select the rendering path after these checks.

The pinned Chromium `content_shell` built and linked in the Debian Distrobox. The probes run a local fixture in separate GTK windows. Tests used private GNOME Shell 51.1 Wayland displays at 60 Hz, with window-width changes tested at 100% on 1440×900 and at 125% on 1920×1080.

- **Native.** Both toolkits use the same Wayland client library. Chromium stores its surface owner in listener data so GTK can handle pointer entry safely. The native compositor applies libadwaita's default radius to the page's right corners. GTK resize events update the Chromium viewport, and Wayland commits the clip with the GTK frame. The fixture stayed inside the window during a horizontal shrink and a diagonal drag while the renderer held an old frame.
- **Capture.** GTK preserves frame proportions while Chromium updates the viewport. The source toplevel is unmapped once the first frame arrives, and Chromium continues supplying buffers. The private session verified moving frames, clicks, plain text, scrolling, overlay coverage, and live width changes using a square on the page.

Both probes use Chromium's overlay scrollbars. The fixture kept its full layout width, showed the thumb during scrolling, and hid it at idle. GTK owns the page context menu and its Reload Page action. Tests exercised a secondary-button event and Escape and outside-click dismissal. Capture now restarts its stream when Chromium replaces the page's frame sink. Three consecutive reloads at each scale displayed the new page's animation in GTK and accepted clicks on the new page.

At 100% and 125%, the capture probe scrolled while the mouse held the scrollbar thumb, stopped dragging on release, and responded to the arrow keys with the page focused. Simulated Wayland trackpad gestures passed through GTK and zoomed Chromium in and back out around the gesture position. The probe honored a page's cancellation of pinch-generated wheel events.

In the native probe, GTK owns keyboard focus and the input method for the embedded page. F6 moves focus between the sidebar and the page. At 100% and 125%, the GNOME Wayland fixture accepted typing, selection, Tab and Space on page controls, and IBus Pinyin preedit, commit, and cancellation. The candidate menu opened beside the page field. Switching focus while using Pinyin sent the composed text to the active field. A synthetic password entered through GTK's local compose context stayed out of Wayland surrounding-text requests. Both probes also passed the context-menu, width-change, and reload checks at 125%.

The runs used disposable profiles and `--site-per-process`. Sampled renderer processes had their own PID namespaces, seccomp filtering, and `NoNewPrivs` set. The probes now drain window and buffer teardown callbacks before Chromium stops its UI scheduler. Three launches and closes per probe through `engine/run.sh` then exited cleanly with Chromium's dangling-pointer checks enabled.

The live preview uses the native Wayland path in the Explorer shell. One native surface presents the selected page. Loaded background tabs keep their Chromium state and the others remain session records. The upstream changes are recorded in the [probe installer](../engine/install-probes.py).

## Performance

On GNOME Wayland at 1440×900 and 60 Hz, the two probes presented the same animated fixture at about 60 updates per second. The 95th-percentile interval in Wayland presentation feedback was 16.9 ms for native and 16.8 ms for capture. In three separate resource trials per path, median process-tree PSS was 438 MiB for native and 456 MiB for capture. CPU during the six-second animation sample was 33% and 42% of one core, respectively. GTK and Chromium share the browser process in these probes. The median browser and GTK process PSS was 126 MiB for native and 141 MiB for capture. Median pointer-down to visible feedback in the GNOME PipeWire recording was 104 ms for native and 68 ms for capture across 60 events per path. The recording includes compositor and recorder latency. This comparison covers a single page.

Use fixed hardware running GNOME Wayland at 60 Hz and fixed synthetic sessions. Record cold startup to a responsive address field and restored sidebar.

For the live browsing workload, run with 10 loaded tabs at both 1,000 and 10,000 total tabs. Use one interactive foreground page, one background page playing local media, and eight idle background pages. Keep the other 990 or 9,990 tabs unloaded as session records. Use the same fixture pages, origins, profiles, and interactions at both sizes. Confirm the live tab count at the start and end of each measurement. Measure scrolling, input, and switching among loaded tabs and Spaces during the workload. Measure activation from an unloaded tab and verify discard in a separate trial.

Record model timings, GTK shell measurements, and Chromium process measurements independently. Report PSS and CPU for the full process tree as well, with CPU measured as a percentage of one core over 60 seconds.

| Test | Target |
| --- | --- |
| Restore 10,000 unloaded tabs | Within 2 seconds |
| Frame delivery at 60 Hz | At least 95% on time |
| Activate tab to page or loading state | p95 within 50 ms |
| Search and switch Spaces | p95 within 100 ms |
| PSS growth from 1,000 to 10,000 tabs with the same loaded pages | At most 32 MiB |
| Idle baseline with 10,000 total tabs and one static page loaded | At most 400 MiB PSS and 1% of one core over 60 seconds |

The first GTK fixture run on a private GNOME session at 1440×900 and 60 Hz reported 375 ms startup, 17 ms p95 tab activation, 85 ms p95 Space switching, 92% on-time frame intervals, 96 MiB PSS, and 0.05% of one CPU core at 10,000 records. The session used GNOME OS 51 and a synthetic page. The comparable Weston pair showed 6.2 MiB PSS growth.

### Live preview measurements

`engine/benchmark.py` ran the pinned Chromium build on a private GNOME OS 51.1 Wayland display at 1440×900 and 60 Hz using AMD Radeon Renoir graphics. The standalone and live viewports were 930×800. Both live trials used the one-spare policy and kept ten pages loaded, including a background audio page and eight idle pages during the foreground tests. The extra stress trial added two background workers to the foreground WebGL scene while audio continued playing.

| Metric | Standalone Chromium | Live at 1,000 records | Live at 10,000 records |
| --- | ---: | ---: | ---: |
| Canvas 2D and scrolling, on-time frames | 99.16% | 99.44% | 99.44% |
| WebGL, on-time frames | 99.44% | 100.00% | 100.00% |
| 1080p60 VP9, dropped frames in six seconds | 1 | 2 | 0 |
| 4K60 VP9, dropped frames in six seconds | 0 | 0 | 1 |
| Page click to presentation p95 in the 2D fixture | 98.18 ms | 98.58 ms | 98.24 ms |
| Loaded-tab activation to next GTK frame p95 under stress | — | 5.85 ms | 6.25 ms |
| Space switch to next GTK frame p95 under stress | — | 41.01 ms | 67.61 ms |
| Idle PSS with one static page loaded | — | 389.29 MiB | 390.98 MiB |

Frame timing uses compositor presentation feedback and an 18.33 ms deadline at 60 Hz. Click timing uses Chromium’s presented input events. Both live runs had 30 presented samples from 30 presses. Each stress run included 24 tab activations and eight Space switches. WebGL used the GPU and both video resolutions used `VaapiVideoDecoder`. The tested setup returned no WebGPU adapter.

At 10,000 records and ten loaded pages, the full process tree used 693–748 MiB PSS across the supported foreground scenes. Every matching scene stayed within the 32 MiB growth budget from 1,000 to 10,000 records. The 60-second idle sample at 10,000 records used 0.1% of one CPU core and met the 400 MiB PSS target. The separate Weston shell smoke test measured 4.57 MiB PSS growth and 91.16% on-time frames at 10,000 records. The harness records individual Chromium process groups and the combined browser and GTK process. [Benchmark harness](../engine/benchmark.py)

The live launcher restored a saved loopback page, delivered a click to it, and closed cleanly. The native probe configured its Wayland surface and the capture probe imported a DMA-BUF frame. Both probe launchers closed cleanly. At 125% scaling, the live preview passed back/forward, reload, the context menu, sidebar show and hide, switching between Spaces with shared and separate profiles, and discarding and reopening a tab. Sampled renderers had a separate PID namespace, seccomp filtering, and `NoNewPrivs`. Physical trackpad pinch and the installed Flatpak graphics path remain acceptance checks.

A short idle comparison with 10,000 saved records and one loaded page measured 452 MiB PSS with two spare renderers, 442 MiB with one, and 427 MiB with zero. The first cross-site commit took 58, 68, and 117 ms respectively, with one navigation sampled per setting. The live preview keeps one spare renderer to save memory while retaining a warm process for navigation.

### Webpage fullscreen and real-site performance

The development build passed native fullscreen on a private 1440×900 GNOME Wayland display. A trusted click filled the display. Esc restored the viewport and preserved an existing F11 fullscreen session. Page-initiated exit, tab switching and tab closure restored the expected window state. A fixture request made without a user gesture was denied.

On that display, YouTube's video reached 1440×810 after playback had settled and continued playing after Esc. In early playback trials the browser reached fullscreen while the player stayed inline. Include a click as soon as the fullscreen control is available in the next compatibility run.

The optimized Chromium build linked and passed the native fullscreen and Esc fixture on a private 1920×1080 GNOME Wayland display at 165 Hz. Both sampled renderers passed the sandbox checks.

In the optimized 60 Hz fixture run, both sessions kept ten pages loaded. At 10,000 saved tabs, loaded-tab and Space switching reached the next GTK frame in 2.06 ms and 45.16 ms at p95. The largest process-tree PSS increase from 1,000 to 10,000 records was 8.63 MiB. With one static page loaded, the 60-second idle baseline used 326.88 MiB PSS and 0.06% of one CPU core. The six-second local 4K60 sample dropped zero of 368 frames. The 1080p60 sample at 10,000 records dropped nine of 367 frames and delivered 91.48% on time.

Use `EXPLORER_ENGINE_VARIANT=release` for paired performance measurements. Run live and standalone from the same Chromium binary with disposable profiles, matching viewports and display refresh. Record the browser build, decoder, codec and playback state for each media trial.

The optimized build passed the Speedometer 3.1 gate on the reference laptop. Three paired runs used a 930×800 viewport on a private 165 Hz GNOME Wayland display. Both variants were focused and visible before each run. Explorer scored 19.5, 19.9 and 19.5. Standalone scored 19.8, 19.3 and 19.1. The medians were 19.5 and 19.3, respectively.

The December 4 [public benchmark pass](benchmark-suite.md) measured one fresh pair per suite at 930×800 and 165 Hz, using the optimized pin. The browser kept one benchmark page active. Each MotionMark and WebXPRT run recovered from one GPU-process restart, so those scores are diagnostic. WebXPRT confirmed all seven workloads in both variants.

| Benchmark | Explorer | Standalone |
| --- | ---: | ---: |
| Speedometer 3.1 | 19.8 | 19.4 |
| JetStream 3.0 | 205.50 | 203.65 |
| MotionMark 1.3.2 | 731.97 | 800.19 |
| WebGL Aquarium, 1,000 fish | 164.76 fps | 164.90 fps |
| WebXPRT 5 | 72 | 74 |

The paired YouTube resize trial used 720p VP9 and VA-API decoding in both variants. During playback the first player layout change took 48–67 ms in Explorer and 39–68 ms in standalone. The longest gap between player layout updates was about 139 ms in both. With playback paused, peak gaps reached 159 ms in Explorer and 130 ms in standalone. These samples end at player layout. The optimized standalone build also reproduced the signed-out stream stall at about 59.9 seconds.

| Test | Target on the reference laptop |
| --- | --- |
| Speedometer 3.1 | Three paired trials. Median at least 13 and within 10% of standalone |
| Right-edge drag with YouTube playing and paused | p95 within 50 ms to the first correctly sized presentation. No stale size for longer than 100 ms during a continuous drag |
| Local 1080p60 and 4K60 fullscreen | At most one dropped frame per fullscreen enter or exit at p95, measured against steady playback |
| Continuous local 4K60 playback | Play for at least three minutes with no GPU process restart. Verify the supported VA-API decoder |
| Visible 4K60 YouTube playback | At least three minutes of steady playback with frame counts at the start and end. Verify the VA-API decoder where supported |

The local transition test uses continuous 1080p60 and 4K60 VP9 clips and native input on a private 1920×1080 GNOME Wayland display at 165 Hz. Explorer keeps either one or ten tabs loaded out of 10,000 saved records. Its first trial produced an intermediate 1576×1080 viewport on all 20 fullscreen exits. The sidebar now returns when GNOME restores the window. The updated untraced trial produced one viewport change on each exit and zero dropped frames across 40 fullscreen transitions.

The first local clip with ten live tabs hit Chromium's 100 ms Wayland frame-callback recovery timer several times during steady playback. Chromium had acknowledged damage without submitting a new frame. Explorer now checks for a submission after two refresh intervals in that case. It uses Chromium's regular recovery timer when a frame is queued or a callback is pending. In the paired two-second 4K60 samples, the ten-tab run went from 15 drops in 124 frames and a 113.6 ms video-frame gap to zero drops in 120 frames and a 25.7 ms gap. The 1080p60 ten-tab retest also had zero drops during steady playback.

| Resize workload | Standalone p95 | Explorer p95, one live tab | Explorer p95, ten live tabs |
| --- | ---: | ---: | ---: |
| Local 1080p60 VP9 | 24.50 ms | — | 36.56 ms |
| Local 4K60 VP9 | 32.10 ms | 41.27 ms | 36.91 ms |
| YouTube 4K60 VP9 | 86.91 ms | 85.34 ms | 89.23 ms |

All 36 local stepped resize requests per tested variant reached the expected page size before the next request. The longest gap between presented viewport size changes was 36.47 ms across the local Explorer runs. The YouTube run matched 32, 16, and 20 of 36 stepped requests, respectively. Its page resize events went up to 154.1 ms apart during continuous drag. Explorer dropped at most one frame per YouTube fullscreen transition in this run. The ten-tab session dropped one frame across three resizes. Report missed steps alongside p95, which describes requests that matched before the next input.

In a focused YouTube trace, p95 input to GNOME configure was about 5 ms in both variants. The Explorer viewport followed the configure in 2.74 ms at p95. From viewport to the page's resize event took 86.55 ms at p95 in Explorer and 82.32 ms in standalone. The renderer trace shows time both before Chromium handles the visual properties and after handling them before the page emits a resize event.

The December 4 4K60 retry kept ten live pages out of 10,000 records in Explorer. Both variants used VA-API decoding. Each comparison included two drags with 12 stepped moves per drag. The p95 column uses steps that reached a matching layout and Wayland presentation before the next input. The deadline column counts every requested step.

| Workload | Matched steps | Correct presentation within 50 ms | Matched p95 | Longest gap between size changes during continuous drag |
| --- | ---: | ---: | ---: | ---: |
| Explorer playing | 7/24 | 5/24 | 87.14 ms | 40.49 ms |
| Standalone playing | 24/24 | 18/24 | 55.92 ms | 31.40 ms |
| Explorer paused | 12/24 | 0/24 | 89.10 ms | 37.21 ms |
| Standalone paused | 7/24 | 1/24 | 77.52 ms | 24.12 ms |

During Explorer playback, page resize events were up to 132.1 ms apart even as the presented dimensions changed. Explorer dropped one frame across the two playing drags and one across four fullscreen transitions. The standalone samples dropped zero and two frames, respectively. Both browser variants filled the display in fullscreen and restored the viewport afterward. The resize target remains open.

All 24 stepped requests per playing state reached GNOME configure in both variants. Explorer's p95 input-to-configure time was 5.31 ms playing and 6.35 ms paused. All 24 GTK viewport updates per state then followed in 2.68 ms and 2.88 ms at p95. Among steps with a matching page resize event, the interval from the GTK viewport update to the page event reached 78.99 ms and 83.94 ms at p95. Continue tracing the Chromium visual-properties and page layout stages. The local timing summary is `build/verification-2026-12-04/resize-configure-timings.json`.

The updated Explorer release again stalled at 59.922 seconds in the signed-out 4K60 YouTube trial. The buffered range ended at 60.001 seconds. The VA-API decoder reported zero drops in 3,411 frames during the measured steady portion before the stream stopped advancing. The three-minute playback gate remains open.

Chrome for Testing `158.0.8127.107` and standalone Content Shell reproduced the same 59.92-second interruption on that clip. A second clip at 1080p with the Dav1d AV1 decoder reset in all three. The last samples before reset were approximately 42–45 seconds with the buffered range again ending at 60.001 seconds. Each second-clip network summary recorded ten 124-byte HTTP 200 responses from the media endpoint. The reason for those responses remains open. [YouTube tracking](https://github.com/azizkoumenji/explorer/issues/10)

Run the [video transition harness](../engine/video-transitions.py) after building the release engine and GTK shell. It writes a JSON report with the video counters and the matched compositor presentations. Add `--youtube --heights 2160` for the public clip and `--protocol-trace` for Wayland configure events.

```sh
dbus-run-session -- env EXPLORER_ENGINE_VARIANT=release \
    PULSE_SERVER="unix:$XDG_RUNTIME_DIR/pulse/native" \
    python3 engine/video-transitions.py --trace-pipeline
```

The updated release opened and closed through the live, standalone, native, and capture launchers. At 60 Hz, the 10,000-record regression kept ten tabs loaded and measured 2.38 ms for loaded-tab activation and 44.8 ms for a Space switch at p95. The 2D, WebGL, 1080p60, and 4K60 scenes delivered at least 99.44% of browser frames on time in that run. The WebGPU check returned no adapter.

The 165 Hz mixed-site trial held ten loaded tabs out of 10,000. Google Earth changed camera position and had an 11.91 ms p95 animation interval. Reddit scrolled, opened a fixed article with a click, scrolled the article, and navigated back. Feed scroll reached 8.2 ms at p95. Loaded tab and Space switching measured 3.87 ms and 56.42 ms at p95. The YouTube frame counters increased by 123 drops over 626 frames while switching away and back with the video playing. The shorter steady portion before switching showed zero drops in 210 frames. Background local audio kept playing throughout. The report is `build/verification-2026-12-04/mixed-sites.json`.

A longer local 4K60 VP9 fixture stopped at 118.33 seconds in Explorer and 118.69 seconds in standalone. An Explorer retry stopped at 118.28 seconds. Both used VA-API and had local media buffered beyond the stopping time. Chromium logged a GPU context loss reported by Skia and a decode error. Whole-GPU memory use was lower in the Explorer retry. The sustained local playback gate remains open alongside the graphics benchmark restarts. [GPU stability](https://github.com/azizkoumenji/explorer/issues/13)

The installed developer Flatpak passed a native webpage click, cross-site frame script execution and clean shutdown on GNOME Platform 51. Three identified renderers had a nested PID namespace, `NoNewPrivs`, and two seccomp filters. The browser retained `--site-per-process`. A local 4K clip played for 2.12 seconds with 1 drop in 133 frames in the final smoke test. The desktop ScreenCast portal answered a version query from the installed app. Verify the installed decoder, sustained playback, fullscreen, and a complete screen-sharing session. [Installed Flatpak tracking](https://github.com/azizkoumenji/explorer/issues/8)

## Daily browsing

- Extend the live navigation and back/forward controls with downloads, favicons, find, per-site zoom, PDF and print, and GNOME browser registration.
- Keep web state isolated per profile. Verify same-profile moves preserve live pages, cross-profile moves reopen from the saved URL, and private windows use temporary state.
- Restore Spaces, folders, scroll, active tabs, and windows after a restart or crash. Add movable and detachable windows, two resizable panes in one profile, named sessions, import from other browsers, and shortcut customization.
- Promote Peek and Little Explore into a tab with the live page intact. Verify regular new-tab gestures, origin display, and routing before navigation.
- Exempt selected and protected tabs from discard. Include calls, capture, media and known unsaved form input in the protection rules. Record renderer memory and CPU in the resource view.
- Exercise keyboard-first navigation, high contrast, dark mode, enlarged text, and assistive technology on the installed build.

## Compatibility

- Test broad Manifest V3 support and extension permissions in each profile. Verify trusted off-store installers and optional Chrome Web Store installs with signed package updates. Explain the Google requests made by the store path.
- Exercise Bitwarden unlock, autofill, saving and passkeys. Verify USB FIDO2 passkeys independently, including GTK permission UI and any packaging-specific native messaging integration.
- Verify camera and microphone in a call, screen and window sharing via the GNOME portal and PipeWire, tab sharing with optional audio, and a trusted Stop Sharing control with the sidebar hidden.

## Privacy and updates

- Verify Chromium's renderer sandbox and Site Isolation in the installed Flatpak. Confirm per-site permissions, cookies, certificate errors, local warnings, and profile data clearing behave correctly.
- Capture clean-profile idle traffic. Disable ambient Google services and telemetry. Local suggestions stay on the device, and chosen search providers receive submitted terms.
- Build and verify two adjacent Chromium security revisions. Release signed packages and a signed update feed, show the restart requirement, and publish corresponding source and third-party notices. Keep store-specific networking separate from engine updates.
