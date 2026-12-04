# Explorer benchmark suite

Run the release engine on GNOME Wayland with disposable profiles. Match the physical machine, power conditions, page viewport, scale, refresh rate, and engine flags. The paired scoring reference is standalone Content Shell from the same pinned build. A clean full Chromium browser is a diagnostic control for site compatibility. User-facing targets live in the [release gates](release-gates.md).

The commands below use the live-preview and benchmark tools in the development checkout. See [project status](project-status.md) for the working build and published code status.

| Public benchmark | Workload and output |
| --- | --- |
| [Speedometer 3.1](https://browserbench.org/Speedometer3.1/) | Web app responsiveness. Use the version already used for the Explorer score gate. |
| [JetStream 3.0](https://browserbench.org/JetStream3.0/) | JavaScript and WebAssembly score. Wait for the complete suite result. |
| [MotionMark 1.3.2](https://browserbench.org/MotionMark1.3.2/) | Graphics and animation score. Use a matched refresh rate and report it with the score. |
| [WebGL Aquarium](https://webglsamples.org/aquarium/aquarium.html?numFish=1000) | Fixed 1,000-fish WebGL scene and matched canvas size. Sample frame intervals after warm-up. |
| [WebXPRT 5](https://www.principledtechnologies.com/benchmarkxprt/webxprt/) | Productivity workloads. Capture the aggregate score from the completed results page. |

Score the normal one-page run first. For a release comparison, take three pairs and alternate browser order. Save the scores, median, range, versions, and environment. Collect diagnostic traces in separate runs. Report interrupted suites alongside completed scores. Treat scores from runs with a GPU restart as diagnostic. Full benchmark acceptance includes every row above.

```sh
dbus-run-session -- env EXPLORER_ENGINE_VARIANT=release \
    python3 engine/benchmark-web.py --rounds 3
```

## Real sites

- **YouTube.** Use the same public clips and record actual resolution, codec, decoder, startup, media progress, buffered range and frame drops. Exercise 1080p60 and 4K60 steady playback, native drag while playing and paused, fullscreen and Escape. Check correctly sized compositor presentations and missed resize deadlines. The signed-out 4K60 gate requires three minutes of steady playback.
- **Google Earth.** Start from the same saved view, wait for tiles, then orbit and zoom. Confirm the scene changes and record frame pacing. Include a physical trackpad check for release acceptance.
- **Reddit or BBC News.** Scroll a feed, open a fixed item, interact, and navigate back. Use a news article if the signed-out Reddit feed is unavailable. Record visible input and page frame timing.
- Repeat the real-site workload with ten live tabs out of 10,000 saved. Keep one foreground page, one background media page, and the remaining live pages idle except for the scripted interactions. Confirm the loaded count, verify sidebar and Space actions, and record process memory and CPU.

```sh
dbus-run-session -- env EXPLORER_ENGINE_VARIANT=release \
    PULSE_SERVER="unix:$XDG_RUNTIME_DIR/pulse/native" \
    python3 engine/benchmark-sites.py
```

The playback harness can select `--youtube-url`, include a full browser with `--profiles standalone live-one stock --stock-browser /path/to/browser`, and report media-response metadata with `--media-delivery`. Use `--cycles 0 --drags 0` for a steady playback comparison. Use `--paused-drags` with `--trace-pipeline` to record a second set of correctly sized presentation timings during paused video.
