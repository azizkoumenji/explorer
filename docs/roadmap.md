# Explorer product roadmap

Explorer is an open-source Linux browser for GNOME, with a C++ GTK 4 and libadwaita shell and a pinned Chromium engine. The native Wayland viewport is the live browsing path. The application puts its controls in a left sidebar and gives the webpage an edge-to-edge right viewport. Flatpak is the release target. The product owner sets priorities and approves merge and release decisions.

Keep the Chromium embedder small and limit upstream changes to the integration and browser capabilities Explorer needs. Keep ambient Google services off. Track upstream security releases automatically and keep the build pinned to an exact tag and commit.

Start with [project status](project-status.md) for current work and [release gates](release-gates.md) for measurable acceptance criteria.

## Window and workspace

- Follow GNOME appearance automatically. Place the close button in the draggable sidebar header, with close as the default window control. The sidebar holds navigation, the address field, site controls, downloads, extensions, Spaces, and the main menu.
- Hide the sidebar for a page-only view. `F9` toggles it, the left edge offers a reveal control, and `Ctrl+L` temporarily reveals and focuses the address field. `F11` uses browser fullscreen and restores the sidebar state. Keep keyboard navigation, focus restoration, high contrast, and assistive technology working.
- Keep the larger Browser Essentials grid and smaller Space Essentials grid sticky. Show two rows before offering overflow. The scrollable tab tree supports folders at multiple levels, subtle connectors, and an indicator when a collapsed folder contains the selected tab.
- Switch Spaces with a horizontal sidebar swipe, the menu, or shortcuts. Restore each Space's selection, expansion, and scroll position.
- Restore the active page first and keep unloaded tabs as session records. **Keep Essentials loaded** defaults off. When enabled, preload Browser and Space Essentials after the shell becomes responsive and keep them awake. Each Essential has a fixed home URL. Unpinning moves it back to the regular tab tree. Provide an individual keep-awake action, protect active media, calls, sharing, and known unsaved input, and expose tab and extension resource use and keep-awake reasons.
- Spaces use the default profile unless assigned another. Browser Essentials are per profile by default. An optional setting shares the definitions while each profile keeps its own page instances, cookies, storage, permissions, and history. Moves within a profile preserve live page state. Cross-profile moves reopen the URL in the destination profile.
- **Peek** previews outbound links from Essentials and ordinary links requesting a new tab. Provide an explicit **Open in Peek**, show the destination, allow promotion to a live tab, and return focus on `Esc`. Ctrl-click and middle-click open regular tabs.
- **Little Explore** opens links from other apps in a compact native window with its origin and profile visible, including when Explorer is closed. Apply domain routing before navigation and fall back to the default profile. Promotion transfers the live page into its routed or last-used Space in that profile. [Live browsing and profiles](https://github.com/azizkoumenji/explorer/issues/2)

## First usable release

- Add find in page, per-site zoom, favicons, history, bookmark import and export, downloads with progress and file reveal, PDF viewing, printing, and GNOME default browser registration.
- Restore multi-window sessions and recover from crashes. Support tab detachment, two resizable panes in one profile, configurable shortcuts, and recent-tab navigation. Provide local search and a command palette by title, domain, and URL across Spaces. Reveal tabs in collapsed folders and support bulk moves, copy links, archive, and undo.
- Reopen closed tabs in their original folders. Deleting a folder lifts its children one level. Provide a separate close-tabs action. Support named sessions from a folder, Space, or window, searchable Archive, and local backups. Preview imports and preserve windows, nesting, Essentials, duplicate URLs, and existing records. [Daily browsing and workspace workflows](https://github.com/azizkoumenji/explorer/issues/4)
- Support Manifest V3 and per-profile extension permissions. Allow trusted off-store installs and optional Chrome Web Store installation. Verify package signatures and store-sourced updates. [Extensions](https://github.com/azizkoumenji/explorer/issues/5)
- Verify desktop password-manager integration with Bitwarden unlock, autofill, and save. Test passkey creation and sign-in with a password manager and with USB FIDO2 independently. [Passwords and passkeys](https://github.com/azizkoumenji/explorer/issues/6)
- Support camera and microphone calls, GNOME portal screen and window sharing, and individual tab sharing with optional tab audio. Keep a trusted **Stop sharing** control accessible with the sidebar hidden. [Calls and sharing](https://github.com/azizkoumenji/explorer/issues/7)
- Use local address suggestions, send search terms on submission, and keep telemetry off. Use temporary private profiles and implement origin display, per-site permissions, certificate errors, local malicious-site and download warnings, and profile data clearing. Preserve Chromium renderer sandboxing and Site Isolation. Verify clean-profile idle traffic and a signed update between Chromium security revisions, including restart behavior and corresponding source. [Flatpak](https://github.com/azizkoumenji/explorer/issues/8) · [Privacy and updates](https://github.com/azizkoumenji/explorer/issues/9)

## Additional requests recorded December 4, 2026

Track delivery in the [future features issue](https://github.com/azizkoumenji/explorer/issues/11).

| Feature | Requested behavior |
| --- | --- |
| Page history gestures | Swipe back or forward within a tab. A back swipe with no earlier history closes that tab. Keep this distinct from swiping over the sidebar to change Spaces. |
| Selection after closing | Closing the focused tab activates the tab used immediately before it. |
| New-tab position | Add a setting to place new tabs at the bottom or beside the focused tab. |
| Insert below | Give the tab context menu an action that creates a new tab directly below that tab. |
| Address-bar bookmarks | Include saved bookmarks in address-bar search. |
| Drag and drop | Reposition tabs by drag and drop in the sidebar tree, including moves into and among folders. |
| Offscreen selected-tab indicator | Show an up or down arrow when the focused tab lies outside the sidebar's visible area. |
| Media mini player | Provide a mini player when playing media loses focus. |
| Split View | Display two or more tabs at once. Start with the two-pane first-release requirement and plan additional panes. |
| DRM streaming | Support authorized protected playback in the Flatpak and verify target streaming services. |
| GNOME web apps | Install a website as a launchable GNOME web app. |
| Built-in uBlock Origin | Provide integrated uBlock Origin support. Verify supported upstream packaging and distribution requirements. |
| Data sync | Sync tabs, folders, Spaces, bookmarks, profiles, history, settings, and Essentials. Design opt-in encrypted sync with explicit profile boundaries and define treatment of credential and private-session data. |
| AI agents | Let users connect a supported account such as ChatGPT for agents to use Explorer with user-visible authorization and profile scoping. |
