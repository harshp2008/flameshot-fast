// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// Implementation of PwCapture: connect one PipeWire stream per monitor, take
// the first usable shared-memory frame of each, then tear everything down.

#ifdef FLAMESHOT_HAVE_PIPEWIRE

#include "screencastpipewire.h"

#include <QSocketNotifier>
#include <QTimer>
#include <mutex>
#include <spa/pod/builder.h>
#include <unistd.h>

void PwCapture::addStream(int screenIndex, quint32 nodeId)
{
    auto slot = std::make_unique<Slot>();
    slot->owner = this;
    slot->screenIndex = screenIndex;
    slot->nodeId = nodeId;
    m_slots.push_back(std::move(slot));
}

QString PwCapture::run(int fd, int timeoutMs)
{
    static std::once_flag once;
    std::call_once(once, []() { pw_init(nullptr, nullptr); });

    m_loop = pw_loop_new(nullptr);
    if (!m_loop) {
        ::close(fd);
        return QObject::tr("pw_loop_new failed");
    }
    pw_loop_enter(m_loop);
    m_context = pw_context_new(m_loop, nullptr, 0);
    if (!m_context) {
        ::close(fd);
        return QObject::tr("pw_context_new failed");
    }
    m_core = pw_context_connect_fd(m_context, fd, nullptr, 0);
    if (!m_core) {
        return QObject::tr("Could not connect to the PipeWire remote");
    }
    static const pw_core_events coreEvents = {
        .version = PW_VERSION_CORE_EVENTS,
        .error = &PwCapture::onCoreError,
    };
    pw_core_add_listener(m_core, &m_coreListener, &coreEvents, this);
    m_haveCoreListener = true;

    for (auto& slot : m_slots) {
        if (QString e = connectStream(*slot); !e.isEmpty()) {
            return e;
        }
    }

    QSocketNotifier notifier(pw_loop_get_fd(m_loop), QSocketNotifier::Read);
    QObject::connect(&notifier,
                     &QSocketNotifier::activated,
                     &m_eventLoop,
                     [this]() { iterate(); });
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &m_eventLoop, [&]() {
        timedOut = true;
        m_eventLoop.quit();
    });
    timer.start(timeoutMs);
    QTimer::singleShot(0, &m_eventLoop, [this]() { iterate(); });
    if (!allDone()) {
        m_eventLoop.exec();
    }
    timer.stop();
    if (timedOut && !allDone()) {
        return QObject::tr("No video frame within %1 ms").arg(timeoutMs);
    }
    return QString();
}

const std::vector<std::unique_ptr<PwCapture::Slot>>& PwCapture::streamSlots()
  const
{
    return m_slots;
}

void PwCapture::check()
{
    if (allDone()) {
        m_eventLoop.quit();
    }
}

bool PwCapture::allDone() const
{
    for (const auto& s : m_slots) {
        if (!s->done) {
            return false;
        }
    }
    return true;
}

void PwCapture::iterate()
{
    if (m_loop) {
        pw_loop_iterate(m_loop, 0);
    }
}

QString PwCapture::connectStream(Slot& slot)
{
    pw_properties* props = pw_properties_new(PW_KEY_MEDIA_TYPE,
                                             "Video",
                                             PW_KEY_MEDIA_CATEGORY,
                                             "Capture",
                                             PW_KEY_MEDIA_ROLE,
                                             "Screen",
                                             nullptr);
    slot.stream = pw_stream_new(m_core, "flameshot-screencast", props);
    if (!slot.stream) {
        return QObject::tr("pw_stream_new failed");
    }
    static const pw_stream_events events = {
        .version = PW_VERSION_STREAM_EVENTS,
        .state_changed = &PwCapture::onStateChanged,
        .param_changed = &PwCapture::onParamChanged,
        .process = &PwCapture::onProcess,
    };
    pw_stream_add_listener(slot.stream, &slot.listener, &events, &slot);

    uint8_t podBuffer[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(podBuffer, sizeof(podBuffer));
    const spa_rectangle minSize{ 1, 1 };
    const spa_rectangle maxSize{ 32768, 32768 };
    const spa_rectangle defSize{ 1920, 1080 };
    const spa_fraction minRate{ 0, 1 };
    const spa_fraction maxRate{ 1000, 1 };
    const spa_fraction defRate{ 30, 1 };
    const spa_pod* params[1];
    params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(
      &b,
      SPA_TYPE_OBJECT_Format,
      SPA_PARAM_EnumFormat,
      SPA_FORMAT_mediaType,
      SPA_POD_Id(SPA_MEDIA_TYPE_video),
      SPA_FORMAT_mediaSubtype,
      SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
      SPA_FORMAT_VIDEO_format,
      SPA_POD_CHOICE_ENUM_Id(5,
                             SPA_VIDEO_FORMAT_BGRx,
                             SPA_VIDEO_FORMAT_BGRx,
                             SPA_VIDEO_FORMAT_BGRA,
                             SPA_VIDEO_FORMAT_RGBx,
                             SPA_VIDEO_FORMAT_RGBA),
      SPA_FORMAT_VIDEO_size,
      SPA_POD_CHOICE_RANGE_Rectangle(&defSize, &minSize, &maxSize),
      SPA_FORMAT_VIDEO_framerate,
      SPA_POD_CHOICE_RANGE_Fraction(&defRate, &minRate, &maxRate)));

    const int rc = pw_stream_connect(
      slot.stream,
      PW_DIRECTION_INPUT,
      slot.nodeId,
      static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT |
                                   PW_STREAM_FLAG_MAP_BUFFERS),
      params,
      1);
    if (rc < 0) {
        return QObject::tr("pw_stream_connect failed: %1")
          .arg(QString::fromUtf8(strerror(-rc)));
    }
    return QString();
}

void PwCapture::teardown()
{
    for (auto& slot : m_slots) {
        if (slot->stream) {
            spa_hook_remove(&slot->listener);
            pw_stream_destroy(slot->stream);
            slot->stream = nullptr;
        }
    }
    if (m_haveCoreListener) {
        spa_hook_remove(&m_coreListener);
        m_haveCoreListener = false;
    }
    if (m_core) {
        pw_core_disconnect(m_core);
        m_core = nullptr;
    }
    if (m_context) {
        pw_context_destroy(m_context);
        m_context = nullptr;
    }
    if (m_loop) {
        pw_loop_leave(m_loop);
        pw_loop_destroy(m_loop);
        m_loop = nullptr;
    }
}

void PwCapture::onCoreError(void* data,
                            uint32_t id,
                            int seq,
                            int res,
                            const char* message)
{
    Q_UNUSED(seq)
    auto* self = static_cast<PwCapture*>(data);
    if (id != PW_ID_CORE) {
        return;
    }
    const QString e = QObject::tr("PipeWire core error %1: %2")
                        .arg(res)
                        .arg(QString::fromUtf8(message));
    for (auto& s : self->m_slots) {
        if (!s->done) {
            s->done = true;
            s->error = e;
        }
    }
    self->check();
}

void PwCapture::onStateChanged(void* data,
                               pw_stream_state,
                               pw_stream_state state,
                               const char* error)
{
    auto* slot = static_cast<Slot*>(data);
    if (state == PW_STREAM_STATE_ERROR) {
        slot->fail(QObject::tr("PipeWire stream error: %1")
                     .arg(QString::fromUtf8(error ? error : "unknown")));
    }
}

void PwCapture::onParamChanged(void* data, uint32_t id, const spa_pod* param)
{
    auto* slot = static_cast<Slot*>(data);
    if (!param || id != SPA_PARAM_Format) {
        return;
    }
    uint32_t mediaType = 0;
    uint32_t mediaSubtype = 0;
    if (spa_format_parse(param, &mediaType, &mediaSubtype) < 0) {
        return;
    }
    if (mediaType != SPA_MEDIA_TYPE_video ||
        mediaSubtype != SPA_MEDIA_SUBTYPE_raw) {
        slot->fail(QObject::tr("Stream is not raw video"));
        return;
    }
    spa_format_video_raw_parse(param, &slot->info);
    switch (slot->info.format) {
        case SPA_VIDEO_FORMAT_BGRx:
            slot->format = ScreenCastPixelFormat::BGRx;
            break;
        case SPA_VIDEO_FORMAT_BGRA:
            slot->format = ScreenCastPixelFormat::BGRA;
            break;
        case SPA_VIDEO_FORMAT_RGBx:
            slot->format = ScreenCastPixelFormat::RGBx;
            break;
        case SPA_VIDEO_FORMAT_RGBA:
            slot->format = ScreenCastPixelFormat::RGBA;
            break;
        default:
            slot->fail(QObject::tr("Unsupported pixel format %1")
                         .arg(slot->info.format));
            return;
    }
    // Only shared memory buffers: no DMA-BUF, so the first buffer can be
    // read with a plain memcpy.
    uint8_t podBuffer[512];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(podBuffer, sizeof(podBuffer));
    const spa_pod* params[1];
    params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(
      &b,
      SPA_TYPE_OBJECT_ParamBuffers,
      SPA_PARAM_Buffers,
      SPA_PARAM_BUFFERS_buffers,
      SPA_POD_CHOICE_RANGE_Int(4, 1, 8),
      SPA_PARAM_BUFFERS_blocks,
      SPA_POD_Int(1),
      SPA_PARAM_BUFFERS_dataType,
      SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemFd) |
                               (1 << SPA_DATA_MemPtr))));
    pw_stream_update_params(slot->stream, params, 1);
}

void PwCapture::onProcess(void* data)
{
    auto* slot = static_cast<Slot*>(data);
    while (pw_buffer* pb = pw_stream_dequeue_buffer(slot->stream)) {
        if (!slot->done) {
            takeFrame(*slot, pb->buffer);
        }
        pw_stream_queue_buffer(slot->stream, pb);
    }
}

void PwCapture::takeFrame(Slot& slot, const spa_buffer* buf)
{
    if (buf->n_datas < 1) {
        return;
    }
    const spa_data& d = buf->datas[0];
    if (!d.data || !d.chunk || d.chunk->size == 0 ||
        (d.chunk->flags & SPA_CHUNK_FLAG_CORRUPTED)) {
        return; // empty/damage-only buffer: wait for the next one
    }
    if (d.type != SPA_DATA_MemFd && d.type != SPA_DATA_MemPtr) {
        slot.fail(QObject::tr("Unexpected buffer type %1").arg(d.type));
        return;
    }
    if (auto* h = static_cast<spa_meta_header*>(spa_buffer_find_meta_data(
          buf, SPA_META_Header, sizeof(spa_meta_header)));
        h && (h->flags & SPA_META_HEADER_FLAG_CORRUPTED)) {
        return;
    }
    const QSize size(slot.info.size.width, slot.info.size.height);
    int stride = d.chunk->stride;
    if (stride <= 0) {
        stride = size.width() * 4;
    }
    const qint64 offset = d.chunk->offset;
    if (offset >= qint64(d.maxsize)) {
        slot.fail(QObject::tr("Buffer offset out of range"));
        return;
    }
    const QImage img = ScreenCastGrabber::imageFromBuffer(
      slot.format,
      size,
      stride,
      static_cast<const uchar*>(d.data) + offset,
      qint64(d.maxsize) - offset);
    if (img.isNull()) {
        slot.fail(QObject::tr("Inconsistent frame buffer (%1x%2, stride %3)")
                    .arg(size.width())
                    .arg(size.height())
                    .arg(stride));
        return;
    }
    slot.image = img;
    slot.done = true;
    slot.owner->check();
}

#endif // FLAMESHOT_HAVE_PIPEWIRE
