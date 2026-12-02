// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ozone/platform/wayland/host/explorer_native_probe.h"

#include "base/explorer_load_probe.h"
#include "ui/ozone/platform/wayland/host/wayland_connection.h"
#include "ui/ozone/platform/wayland/host/wayland_surface.h"
#include "ui/ozone/platform/wayland/host/wayland_window_manager.h"
#include "ui/platform_window/platform_window_init_properties.h"

namespace ui {

ExplorerNativeProbe::ExplorerNativeProbe(PlatformWindowDelegate* delegate,
                                         WaylandConnection* connection)
    : WaylandWindow(delegate, connection) {}

ExplorerNativeProbe::~ExplorerNativeProbe() = default;

void ExplorerNativeProbe::Show(bool inactive) {
  if (subsurface_)
    return;
  auto* parent = static_cast<wl_surface*>(explorer_probe::Api()->parent_surface());
  if (!parent || !connection()->subcompositor()) {
    LOG(ERROR) << "Explorer native probe has no GTK parent or wl_subcompositor.";
    return;
  }
  subsurface_.reset(wl_subcompositor_get_subsurface(
      connection()->subcompositor(), root_surface()->surface(), parent));
  if (!subsurface_)
    return;
  wl_subsurface_set_desync(subsurface_.get());
  auto weak = AsWeakPtr();
  OnSurfaceConfigureEvent();
  if (!weak)
    return;
  connection()->window_manager()->NotifyWindowConfigured(this);
  Place();
  if (!weak)
    return;
  timer_.Start(FROM_HERE, base::Milliseconds(25), this, &ExplorerNativeProbe::Place);
  WaylandWindow::Show(inactive);
  LOG(INFO) << "EXPLORER_NATIVE_SUBSURFACE configured";
}

void ExplorerNativeProbe::Hide() {
  timer_.Stop();
  WaylandWindow::Hide();
  subsurface_.reset();
  connection()->Flush();
}

bool ExplorerNativeProbe::IsVisible() const { return !!subsurface_; }
bool ExplorerNativeProbe::IsSurfaceConfigured() { return !!subsurface_; }

base::WeakPtr<WaylandWindow> ExplorerNativeProbe::AsWeakPtr() {
  return weak_.GetWeakPtr();
}

void ExplorerNativeProbe::OnSequencePoint(int64_t sequence) {
  if (!subsurface_)
    return;
  ProcessSequencePoint(sequence);
  MaybeApplyLatestStateRequest(false);
}

bool ExplorerNativeProbe::OnInitialize(PlatformWindowInitProperties,
                                       PlatformWindowDelegate::State*) {
  return true;
}

void ExplorerNativeProbe::Place() {
  const auto* api = explorer_probe::Api();
  if (api->should_close()) {
    timer_.Stop();
    OnCloseRequest();
    return;
  }
  auto bounds = api->bounds();
  auto next = gfx::Rect(bounds.x, bounds.y, bounds.width, bounds.height);
  if (!last_ || *last_ != next || covered_ != bounds.cover) {
    last_ = next;
    covered_ = bounds.cover;
    auto* parent = static_cast<wl_surface*>(api->parent_surface());
    wl_subsurface_set_position(subsurface_.get(), next.x(), next.y());
    if (bounds.cover)
      wl_subsurface_place_below(subsurface_.get(), parent);
    else
      wl_subsurface_place_above(subsurface_.get(), parent);
    api->parent_redraw();
    connection()->Flush();
    SetBoundsInDIP(gfx::Rect(next.size()));
  }
}

}  // namespace ui
