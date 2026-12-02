// SPDX-License-Identifier: GPL-3.0-or-later
#include "content/shell/browser/explorer_capture_probe.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <utility>

#include "base/containers/span.h"
#include "base/explorer_load_probe.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "components/viz/host/client_frame_sink_video_capturer.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/shell/browser/shell.h"
#include "media/base/video_types.h"
#include "media/capture/mojom/video_capture_buffer.mojom.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "ui/gfx/native_pixmap_handle.h"
#include "ui/views/widget/widget.h"

namespace content {
namespace explorer_probe {
namespace {

class CaptureProbe final : public WebContentsObserver,
                           public viz::mojom::FrameSinkVideoConsumer {
 public:
  explicit CaptureProbe(Shell* shell)
      : WebContentsObserver(shell->web_contents()),
        shell_(shell),
        hold_(web_contents()->IncrementCapturerCount(
            gfx::Size(), /*stay_hidden=*/false, /*stay_awake=*/false, /*is_activity=*/false)) {
    refresh_.Start(FROM_HERE, base::Milliseconds(100), this,
                   &CaptureProbe::Refresh);
  }

  ~CaptureProbe() override { StopCapture(); }

 private:
  using FrameCallbacks = viz::mojom::FrameSinkVideoConsumerFrameCallbacks;

  struct Lease {
    explicit Lease(mojo::PendingRemote<FrameCallbacks> pending)
        : callbacks(std::move(pending)),
          sequence(base::SequencedTaskRunner::GetCurrentDefault()) {}

    ~Lease() {
      if (callbacks.is_bound())
        callbacks->Done();
    }

    static void Release(void* context) {
      auto* lease = static_cast<Lease*>(context);
      if (lease->sequence->RunsTasksInCurrentSequence()) {
        delete lease;
      } else {
        lease->sequence->DeleteSoon(FROM_HERE, lease);
      }
    }

    mojo::Remote<FrameCallbacks> callbacks;
    scoped_refptr<base::SequencedTaskRunner> sequence;
  };

  void Refresh() {
    auto* api = ::explorer_probe::Api();
    if (!web_contents())
      return;
    if (api->should_close()) {
      refresh_.Stop();
      shell_->Close();
      return;
    }
    if (capture_)
      return;
    auto* view = web_contents()->GetRenderWidgetHostView();
    if (!view)
      return;
    capture_ = view->CreateVideoCapturer();
    if (!capture_)
      return;
    capture_->SetFormat(media::PIXEL_FORMAT_ARGB);
    capture_->SetMinCapturePeriod(base::Microseconds(16667));
    capture_->SetAutoThrottlingEnabled(false);
    capture_->Start(
        this, viz::mojom::BufferFormatPreference::kPreferSharedImageWithNativeHandle);
  }

  void StopCapture() {
    if (capture_)
      capture_->StopAndResetConsumer();
    capture_.reset();
  }

  void WebContentsDestroyed() override {
    refresh_.Stop();
    StopCapture();
    ::explorer_probe::Api()->close();
    shell_ = nullptr;
  }

  void OnFrameCaptured(
      media::mojom::VideoBufferHandlePtr data,
      media::mojom::VideoFrameInfoPtr info,
      const gfx::Rect& content,
      mojo::PendingRemote<FrameCallbacks> callbacks) override {
    auto lease = std::make_unique<Lease>(std::move(callbacks));
    if (!data->is_gpu_memory_buffer_handle()) {
      Reject("Explorer probe needs native GPU buffers.");
      return;
    }
    const auto& buffer = data->get_gpu_memory_buffer_handle();
    if (buffer.type != gfx::NATIVE_PIXMAP ||
        info->visible_rect != gfx::Rect(info->coded_size) ||
        content != info->visible_rect) {
      Reject("Explorer probe needs uncropped DMA-BUF frames.");
      return;
    }
    const auto& pixmap = buffer.native_pixmap_handle();
    if (pixmap.planes.empty() || pixmap.planes.size() > 4)
      return;
    ExplorerProbeFrame frame{};
    frame.width = info->coded_size.width();
    frame.height = info->coded_size.height();
    // DRM_FORMAT_ARGB8888 and ABGR8888 are little-endian BGRA and RGBA.
    if (info->pixel_format == media::PIXEL_FORMAT_ARGB) {
      frame.fourcc = 0x34325241;
    } else if (info->pixel_format == media::PIXEL_FORMAT_ABGR) {
      frame.fourcc = 0x34324241;
    } else {
      Reject("Explorer probe does not support this frame format.");
      return;
    }
    frame.planes = pixmap.planes.size();
    frame.modifier = pixmap.modifier;
    for (uint32_t i = 0; i < frame.planes; ++i) {
      const auto& plane = pixmap.planes[i];
      if (plane.offset > std::numeric_limits<uint32_t>::max())
        return;
      base::span(frame.fds)[i] = plane.fd.get();
      base::span(frame.strides)[i] = plane.stride;
      base::span(frame.offsets)[i] = plane.offset;
    }
    if (::explorer_probe::Api()->import_frame(&frame, &Lease::Release, lease.get()))
      lease.release();
  }

  void Reject(const char* reason) {
    if (!rejection_logged_) {
      LOG(WARNING) << reason;
      rejection_logged_ = true;
    }
  }

  void OnNewCaptureVersion(const media::CaptureVersion&) override {}
  void OnFrameWithEmptyRegionCapture() override {}
  void OnStopped() override {
    LOG(WARNING) << "Explorer capture stream stopped.";
  }
  void OnLog(const std::string&) override {}

  raw_ptr<Shell> shell_;
  base::ScopedClosureRunner hold_;
  base::RepeatingTimer refresh_;
  std::unique_ptr<viz::ClientFrameSinkVideoCapturer> capture_;
  bool rejection_logged_ = false;
};

auto& CaptureInstance() {
  static base::NoDestructor<std::unique_ptr<CaptureProbe>> probe;
  return *probe;
}

}  // namespace

void StartCapture(Shell* shell) {
  if (::explorer_probe::Capture() && ::explorer_probe::Api() &&
      ::explorer_probe::Api()->open(false)) {
    CaptureInstance() = std::make_unique<CaptureProbe>(shell);
    if (auto* widget = views::Widget::GetWidgetForNativeWindow(shell->window()))
      widget->Hide();
  }
}

void StopCaptureProbe() {
  CaptureInstance().reset();
}

}  // namespace explorer_probe
}  // namespace content
