// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef CONTENT_SHELL_BROWSER_EXPLORER_CAPTURE_PROBE_H_
#define CONTENT_SHELL_BROWSER_EXPLORER_CAPTURE_PROBE_H_

namespace content {
class Shell;

namespace explorer_probe {
void StartCapture(Shell* shell);
void StopCaptureProbe();
}  // namespace explorer_probe
}  // namespace content

#endif
