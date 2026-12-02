// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef UI_OZONE_PLATFORM_WAYLAND_HOST_EXPLORER_NATIVE_PROBE_H_
#define UI_OZONE_PLATFORM_WAYLAND_HOST_EXPLORER_NATIVE_PROBE_H_

#include <optional>

#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "ui/ozone/platform/wayland/host/wayland_window.h"

namespace ui {

// The compositor owns the child surface. GTK owns the top level.
class ExplorerNativeProbe final : public WaylandWindow {
 public:
  ExplorerNativeProbe(PlatformWindowDelegate* delegate, WaylandConnection* connection);
  ~ExplorerNativeProbe() override;

  void Show(bool inactive) override;
  void Hide() override;
  bool IsVisible() const override;
  bool IsSurfaceConfigured() override;
  void AckConfigure(uint32_t) override {}
  base::WeakPtr<WaylandWindow> AsWeakPtr() override;
  void OnSequencePoint(int64_t sequence) override;

 private:
  bool OnInitialize(PlatformWindowInitProperties,
                    PlatformWindowDelegate::State*) override;
  void UpdateWindowMask() override {}
  void Place();

  wl::Object<wl_subsurface> subsurface_;
  base::RepeatingTimer timer_;
  std::optional<gfx::Rect> last_;
  bool covered_ = false;
  base::WeakPtrFactory<ExplorerNativeProbe> weak_{this};
};

}  // namespace ui

#endif
