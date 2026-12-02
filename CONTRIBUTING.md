# Contributing to Explorer

Use issues for decisions and task acceptance criteria. Use a separate branch or worktree for each scoped change. Include the build or test command, its result, and open verification items in the pull request. Reproduce layout, import, and performance issues with synthetic tabs and disposable profiles.

The `GTK shell` hosted check builds the application and probe module, tests the session model, and exercises the shell in a private Wayland compositor. It runs with read-only repository permissions on fork pull requests. Run Chromium builds and release signing on trusted revisions. Review changes to session-storage formats, permissions, engine dependencies, and release workflows explicitly.

Use the queue in [release gates](docs/release-gates.md) to open focused issues. Record hardware, compositor, display refresh rate, Chromium revision, fixture size, and live page count with published timings. Keep personal browsing histories, profile directories and credentials out of issues and commits.

On GitHub, configure `main` to require reviewed pull requests and the `GTK shell` check. Keep release signing keys in a protected release environment. Enable private vulnerability reporting before distributing downloads. Maintainers approve merges and releases.
