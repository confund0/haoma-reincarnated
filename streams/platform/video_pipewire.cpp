
#include "video_backend.h"
#include "../common/log.h"
#include "../common/video_capture_helpers.h"
#include "../common/video_convert.h"

#include <pipewire/pipewire.h>
#include <spa/param/buffers.h>
#include <spa/param/format-utils.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

namespace haoma::streams {
namespace {

constexpr auto kFirstFrameWait = std::chrono::seconds(5);

std::atomic<bool> g_pw_inited{false};
void ensure_pw_init() {
  bool exp = false;
  if (g_pw_inited.compare_exchange_strong(exp, true)) {
    pw_init(nullptr, nullptr);
  }
}

bool to_pixel_format(uint32_t spa, PixelFormat* out) {
  switch (spa) {
    case SPA_VIDEO_FORMAT_I420: *out = PixelFormat::I420; return true;
    case SPA_VIDEO_FORMAT_NV12: *out = PixelFormat::NV12; return true;
    case SPA_VIDEO_FORMAT_YUY2: *out = PixelFormat::YUY2; return true;
    case SPA_VIDEO_FORMAT_RGB:  *out = PixelFormat::RGB;  return true;
    case SPA_VIDEO_FORMAT_BGR:  *out = PixelFormat::BGR;  return true;
    case SPA_VIDEO_FORMAT_RGBx: *out = PixelFormat::RGBx; return true;
    case SPA_VIDEO_FORMAT_BGRx: *out = PixelFormat::BGRx; return true;
    default: return false;
  }
}

const char* pixel_format_name(PixelFormat f) {
  switch (f) {
    case PixelFormat::I420: return "I420";
    case PixelFormat::NV12: return "NV12";
    case PixelFormat::YUY2: return "YUY2";
    case PixelFormat::RGB:  return "RGB";
    case PixelFormat::BGR:  return "BGR";
    case PixelFormat::RGBx: return "RGBx";
    case PixelFormat::BGRx: return "BGRx";
  }
  return "?";
}

const spa_pod* build_enum_format(spa_pod_builder* b) {
  spa_rectangle size_def{640, 480};
  spa_rectangle size_min{320, 240};
  spa_rectangle size_max{1280, 720};
  spa_fraction rate_def{15, 1};
  spa_fraction rate_min{15, 1};
  spa_fraction rate_max{30, 1};
  spa_pod_frame f;
  spa_pod_builder_push_object(b, &f, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
  spa_pod_builder_add(b,
      SPA_FORMAT_mediaType,    SPA_POD_Id(SPA_MEDIA_TYPE_video),
      SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
      SPA_FORMAT_VIDEO_format, SPA_POD_CHOICE_ENUM_Id(8,
          SPA_VIDEO_FORMAT_I420,
          SPA_VIDEO_FORMAT_I420, SPA_VIDEO_FORMAT_NV12, SPA_VIDEO_FORMAT_YUY2,
          SPA_VIDEO_FORMAT_RGB, SPA_VIDEO_FORMAT_BGR,
          SPA_VIDEO_FORMAT_RGBx, SPA_VIDEO_FORMAT_BGRx),
      SPA_FORMAT_VIDEO_size,
          SPA_POD_CHOICE_RANGE_Rectangle(&size_def, &size_min, &size_max),
      SPA_FORMAT_VIDEO_framerate,
          SPA_POD_CHOICE_RANGE_Fraction(&rate_def, &rate_min, &rate_max),
      0);
  return static_cast<const spa_pod*>(spa_pod_builder_pop(b, &f));
}

const spa_pod* build_buffers(spa_pod_builder* b) {
  spa_pod_frame f;
  spa_pod_builder_push_object(b, &f, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers);
  spa_pod_builder_add(b,
      SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int(
          (1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd) | (1 << SPA_DATA_DmaBuf)),
      0);
  return static_cast<const spa_pod*>(spa_pod_builder_pop(b, &f));
}

class PipeWireCapture final : public VideoCapture {
 public:
  explicit PipeWireCapture(const std::atomic<bool>* stop) : stop_(stop) {}
  ~PipeWireCapture() override { close(); }

  bool open(int width, int height, int fps,
            std::function<void(const uint8_t* i420)> on_frame) override;
  void close() override;

 private:
  static void on_param_changed(void* ud, uint32_t id, const spa_pod* param);
  static void on_process(void* ud);
  static const pw_stream_events kEvents;

  const std::atomic<bool>* stop_;  
  pw_thread_loop* loop_ = nullptr;
  pw_stream* stream_ = nullptr;
  std::function<void(const uint8_t* i420)> on_frame_;
  int out_w_ = 0;
  int out_h_ = 0;
  std::vector<uint8_t> out_;
  int out_fps_ = 0;
  std::unique_ptr<FrameGate> gate_;
  std::atomic<bool> stopped_{false};

  bool have_format_ = false;
  bool gated_ = true;
  PixelFormat format_ = PixelFormat::I420;
  int src_w_ = 0;
  int src_h_ = 0;
  bool logged_format_ = false;
  bool logged_unmapped_ = false;
  bool logged_bad_frame_ = false;

  std::mutex first_mu_;
  std::condition_variable first_cv_;
  bool got_first_ = false;
};

const pw_stream_events PipeWireCapture::kEvents = []() {
  pw_stream_events e{};
  e.version = PW_VERSION_STREAM_EVENTS;
  e.param_changed = &PipeWireCapture::on_param_changed;
  e.process = &PipeWireCapture::on_process;
  return e;
}();

void PipeWireCapture::on_param_changed(void* ud, uint32_t id, const spa_pod* param) {
  auto* self = static_cast<PipeWireCapture*>(ud);
  if (id != SPA_PARAM_Format) return;
  self->have_format_ = false;
  if (!param) return;  

  uint32_t media_type = 0;
  uint32_t media_subtype = 0;
  if (spa_format_parse(param, &media_type, &media_subtype) < 0 ||
      media_type != SPA_MEDIA_TYPE_video || media_subtype != SPA_MEDIA_SUBTYPE_raw) {
    LOG_ERR("pw camera: format is not raw video");
    return;
  }
  spa_video_info_raw info{};
  if (spa_format_video_raw_parse(param, &info) < 0) {
    LOG_ERR("pw camera: cannot read the video format");
    return;
  }
  if (!to_pixel_format(info.format, &self->format_)) {
    LOG_ERR("pw camera: format %u was not offered", info.format);
    return;
  }
  self->src_w_ = (int)info.size.width;
  self->src_h_ = (int)info.size.height;
  self->gated_ = info.framerate.denom == 0 ||
                 (uint64_t)info.framerate.num > (uint64_t)self->out_fps_ * info.framerate.denom;
  self->have_format_ = true;
  if (!self->logged_format_) {
    self->logged_format_ = true;
    LOG_INFO("pw camera: format %s %dx%d at %u/%u fps, gate %s",
             pixel_format_name(self->format_), self->src_w_, self->src_h_,
             info.framerate.num, info.framerate.denom, self->gated_ ? "on" : "off");
  }

  uint8_t buf[256];
  spa_pod_builder b;
  spa_pod_builder_init(&b, buf, sizeof(buf));
  const spa_pod* params[1] = {build_buffers(&b)};
  pw_stream_update_params(self->stream_, params, 1);
}

void PipeWireCapture::on_process(void* ud) {
  auto* self = static_cast<PipeWireCapture*>(ud);
  if (self->stopped_.load()) return;

  pw_buffer* pb = pw_stream_dequeue_buffer(self->stream_);
  if (!pb) return;

  const int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
  spa_buffer* sb = pb->buffer;
  if (!self->have_format_ || sb->n_datas < 1 || (self->gated_ && !self->gate_->Pass(now_ns))) {
    pw_stream_queue_buffer(self->stream_, pb);
    return;
  }

  PlaneData blocks[3] = {};
  const int n = sb->n_datas < 3 ? (int)sb->n_datas : 3;
  bool unmapped = false;
  for (int i = 0; i < n; i++) {
    const spa_data& d = sb->datas[i];
    if (!d.data || !d.chunk) unmapped = true;
    blocks[i].data = static_cast<const uint8_t*>(d.data);
    blocks[i].offset = d.chunk ? d.chunk->offset : 0;
    blocks[i].stride = d.chunk ? d.chunk->stride : 0;
    blocks[i].maxsize = d.maxsize;
  }
  if (unmapped) {
    if (!self->logged_unmapped_) {
      self->logged_unmapped_ = true;
      LOG_ERR("pw camera: buffer not mapped (data type %u), frames skipped",
              sb->datas[0].type);
    }
    pw_stream_queue_buffer(self->stream_, pb);
    return;
  }

  SourceFrame src{};
  bool ok = FillSourceFrame(self->format_, self->src_w_, self->src_h_, blocks, n, &src) &&
            ConvertToI420(src, self->out_w_, self->out_h_, self->out_.data());
  pw_stream_queue_buffer(self->stream_, pb);
  if (!ok) {
    if (!self->logged_bad_frame_) {
      self->logged_bad_frame_ = true;
      LOG_ERR("pw camera: frame layout not readable (%d blocks), frames skipped", n);
    }
    return;
  }

  self->on_frame_(self->out_.data());
  if (!self->got_first_) {
    std::lock_guard<std::mutex> lk(self->first_mu_);
    self->got_first_ = true;
    self->first_cv_.notify_all();
  }
}

bool PipeWireCapture::open(int width, int height, int fps,
                           std::function<void(const uint8_t* i420)> on_frame) {
  if (loop_) return true;
  on_frame_ = std::move(on_frame);
  out_w_ = width;
  out_h_ = height;
  out_.assign((size_t)width * (size_t)height * 3 / 2, 0);
  out_fps_ = fps > 0 ? fps : 15;
  gate_ = std::make_unique<FrameGate>(out_fps_);
  stopped_.store(false);
  have_format_ = false;
  logged_format_ = false;
  logged_unmapped_ = false;
  logged_bad_frame_ = false;
  got_first_ = false;
  ensure_pw_init();

  loop_ = pw_thread_loop_new("haoma-cam", nullptr);
  if (!loop_) { LOG_ERR("pw_thread_loop_new (camera) failed"); return false; }

  pw_properties* props = pw_properties_new(
      PW_KEY_MEDIA_TYPE,     "Video",
      PW_KEY_MEDIA_CATEGORY, "Capture",
      PW_KEY_MEDIA_ROLE,     "Camera",
      PW_KEY_NODE_NAME,      "haoma-cam",
      PW_KEY_APP_NAME,       "haoma-cam",
      nullptr);

  stream_ = pw_stream_new_simple(pw_thread_loop_get_loop(loop_), "haoma-cam",
                                 props, &kEvents, this);
  if (!stream_) {
    LOG_ERR("pw_stream_new_simple (camera) failed");
    close();
    return false;
  }

  uint8_t buf[1024];
  spa_pod_builder b;
  spa_pod_builder_init(&b, buf, sizeof(buf));
  const spa_pod* params[1] = {build_enum_format(&b)};

  int rc = pw_stream_connect(
      stream_, PW_DIRECTION_INPUT, PW_ID_ANY,
      static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
      params, 1);
  if (rc < 0) {
    LOG_ERR("pw_stream_connect (camera) rc=%d", rc);
    close();
    return false;
  }
  if (pw_thread_loop_start(loop_) != 0) {
    LOG_ERR("pw_thread_loop_start (camera) failed");
    close();
    return false;
  }

  bool got = false;
  {
    const auto until = std::chrono::steady_clock::now() + kFirstFrameWait;
    std::unique_lock<std::mutex> lk(first_mu_);
    while (!got_first_ && !(stop_ && stop_->load()) &&
           std::chrono::steady_clock::now() < until) {
      first_cv_.wait_for(lk, std::chrono::milliseconds(100));
    }
    got = got_first_;
  }
  if (!got) {
    if (stop_ && stop_->load()) {
      LOG_INFO("pw camera: open stopped");
    } else {
      LOG_ERR("pw camera: no frame within %lld s",
              (long long)std::chrono::seconds(kFirstFrameWait).count());
    }
    close();
    return false;
  }
  return true;
}

void PipeWireCapture::close() {
  stopped_.store(true);
  if (loop_) pw_thread_loop_stop(loop_);
  if (stream_) { pw_stream_destroy(stream_); stream_ = nullptr; }
  if (loop_)   { pw_thread_loop_destroy(loop_); loop_ = nullptr; }
}

}  

std::unique_ptr<VideoCapture> make_video_capture(const VideoCaptureConfig& cfg) {
  if (!cfg.y4m_source.empty()) return make_y4m_capture(cfg.y4m_source);
  return std::make_unique<PipeWireCapture>(cfg.stop);
}

}  
