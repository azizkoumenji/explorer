# Security policy

Use the repository's GitHub Security tab to make a private vulnerability report. Describe the affected revision, package, operating system, and what you observed. Keep credentials and real browsing data out of reports.

The repository currently provides development fixtures and experimental Chromium embedding code. A browser release requires a verified Chromium sandbox, active Site Isolation, a current Linux stable engine, signed updates, and tests of permissions and profile isolation.

`python3 engine/check-upstream.py` compares the recorded tag and commit with Chromium's Linux stable release. The scheduled workflow reports drift. Maintainers review the revision, run the acceptance tests, and publish a signed rebuild when an update is required.
