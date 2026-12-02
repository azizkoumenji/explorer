// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BASE_EXPLORER_LOAD_PROBE_H_
#define BASE_EXPLORER_LOAD_PROBE_H_

#include <dlfcn.h>

#include "base/command_line.h"
#include "base/explorer_probe_api.h"
#include "base/files/file_path.h"
#include "base/logging.h"

namespace explorer_probe {

inline const ExplorerProbeApi* Api() {
  static const auto* api = []() -> const ExplorerProbeApi* {
    const auto path = base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(
        "explorer-probe-library");
    if (!path.IsAbsolute())
      return nullptr;
    // Keep the DSO alive through Chromium and GDK's shutdown callbacks.
    auto* library = dlopen(path.value().c_str(), RTLD_LOCAL | RTLD_NOW);
    if (!library) {
      LOG(ERROR) << dlerror();
      return nullptr;
    }
    auto load = reinterpret_cast<const ExplorerProbeApi* (*)()>(
        dlsym(library, "explorer_probe_api"));
    const auto* result = load ? load() : nullptr;
    return result && result->version == 1 ? result : nullptr;
  }();
  return api;
}

inline bool Native() {
  return base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
             "explorer-probe") == "native";
}

inline bool Capture() {
  return base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
             "explorer-probe") == "capture";
}

}  // namespace explorer_probe

#endif
