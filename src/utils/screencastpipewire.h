// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// PipeWire side of the ScreenCast backend. Only included when Flameshot is
// built with libpipewire (FLAMESHOT_HAVE_PIPEWIRE).

#pragma once

#include "screencastgrabber.h"

#include <QEventLoop>
#include <QImage>
#include <QString>
#include <memory>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <vector>

/// Reads the first frame of several PipeWire nodes. Runs the PipeWire loop
/// inside the calling (Qt) thread through a QSocketNotifier, so no thread or
/// lock is needed. Not reentrant; use one instance per capture.
class PwCapture
{
public:
    /// State of one monitor's stream and the frame read from it.
    struct Slot
    {
        PwCapture* owner = nullptr;
        int screenIndex = -1;
        quint32 nodeId = 0;
        pw_stream* stream = nullptr;
        spa_hook listener{};
        spa_video_info_raw info{};
        ScreenCastPixelFormat format = ScreenCastPixelFormat::BGRx;
        bool done = false;
        QImage image;
        QString error;

        void fail(const QString& e)
        {
            if (!done) {
                done = true;
                error = e;
            }
            owner->check();
        }
    };

    ~PwCapture() { teardown(); }

    /// Queues the node to read for `screenIndex`; call before run().
    void addStream(int screenIndex, quint32 nodeId);

    /// Takes ownership of `fd`. Returns an error string, empty on success
    /// (per-stream errors stay in the slots).
    QString run(int fd, int timeoutMs);

    /// The queued streams with their frames or errors, after run().
    const std::vector<std::unique_ptr<Slot>>& streamSlots() const;

    /// Stops waiting once every stream has a frame or an error.
    void check();

private:
    bool allDone() const;

    void iterate();

    QString connectStream(Slot& slot);

    void teardown();

    static void onCoreError(void* data,
                            uint32_t id,
                            int seq,
                            int res,
                            const char* message);

    static void onStateChanged(void* data,
                               pw_stream_state,
                               pw_stream_state state,
                               const char* error);

    static void onParamChanged(void* data, uint32_t id, const spa_pod* param);

    static void onProcess(void* data);

    static void takeFrame(Slot& slot, const spa_buffer* buf);

    pw_loop* m_loop = nullptr;
    pw_context* m_context = nullptr;
    pw_core* m_core = nullptr;
    spa_hook m_coreListener{};
    bool m_haveCoreListener = false;
    QEventLoop m_eventLoop;
    std::vector<std::unique_ptr<Slot>> m_slots;
};
