# Explorer release gates

The two Linux Wayland probes evaluate GTK-owned DMA-BUF import and a Chromium-owned subsurface within a GTK window. Measure the same local Chromium fixture for both. Verify whole-page rendering, resize, fractional scale, keyboard and pointer focus, IME input, overlay coverage, and buffer or surface teardown. Record the upstream files changed by each path. Select the rendering path after these checks.

The first draft compiled both probes and their Chromium integration objects with the pinned toolchain. In a private GNOME Wayland session, the GTK host exposed the expected Wayland parent and viewport for both modes. The capture host imported and released a synthetic GBM DMA-BUF. The full Chromium link and rendered-page checks are still pending.

## Performance

Use fixed hardware running GNOME Wayland at 60 Hz and fixed synthetic sessions. Record cold startup to a responsive address field and restored sidebar. Measure points during scrolling, switching, and input with a busy live page. Measure PSS across the browser and renderer process tree and CPU as a percentage of one core.

| Test | Target |
| --- | --- |
| Restore 10,000 unloaded tabs | Within 2 seconds |
| Frame delivery at 60 Hz | At least 95% on time |
| Activate tab to page or loading state | p95 within 50 ms |
| Search and switch Spaces | p95 within 100 ms |
| PSS growth from 1,000 to 10,000 unloaded tabs | At most 32 MiB |
| Idle 10,000 tabs and one static page | At most 400 MiB PSS and 1% of one core over 60 seconds |

The first GTK fixture run on a private GNOME session at 1440×900 and 60 Hz reported 375 ms startup, 17 ms p95 tab activation, 85 ms p95 Space switching, 92% on-time frame intervals, 96 MiB PSS, and 0.05% of one CPU core at 10,000 records. The session used GNOME OS 51 and a synthetic page. The comparable Weston pair showed 6.2 MiB PSS growth. Full browser measurements require the selected Chromium path and the busy-page fixture.

## Daily browsing

- Wire live Chromium navigation, history, downloads, favicons, find, per-site zoom, PDF and print, and GNOME browser registration to the shell.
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
