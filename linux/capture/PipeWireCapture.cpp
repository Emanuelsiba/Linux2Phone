#include "PipeWireCapture.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

class PipeWireCapture::Impl {
public:
    Impl()
    {
        pw_init(nullptr, nullptr);
    }

    ~Impl()
    {
        stop();
        pw_deinit();
    }

    QString start()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_running.load()) {
            return {};
        }

        m_error.clear();
        m_running = true;
        m_thread = std::thread([this]() { runLoop(); });

        for (int elapsed = 0; elapsed < 200 && m_running.load(); ++elapsed) {
            if (m_streaming.load()) {
                break;
            }
            if (!m_error.isEmpty()) {
                m_running = false;
                if (m_loop) {
                    pw_main_loop_quit(m_loop);
                }
                if (m_thread.joinable()) {
                    m_thread.join();
                }
                return m_error;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        if (!m_streaming.load()) {
            m_error = QStringLiteral(
                "Não foi possível conectar à saída de áudio. "
                "Verifique se o PipeWire está ativo.");
            m_running = false;
            if (m_loop) {
                pw_main_loop_quit(m_loop);
            }
            if (m_thread.joinable()) {
                m_thread.join();
            }
        }
        return m_error;
    }

    void stop()
    {
        if (!m_running.exchange(false)) {
            return;
        }

        if (m_loop) {
            pw_main_loop_quit(m_loop);
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }

        m_stream = nullptr;
        m_loop = nullptr;
        m_streaming = false;
        m_error.clear();
    }

    bool running() const
    {
        return m_running.load() && m_streaming.load();
    }

    void setFrameCallback(FrameCallback callback)
    {
        std::lock_guard<std::mutex> lock(m_callbackMutex);
        m_callback = std::move(callback);
    }

    std::vector<float> latestFrames() const
    {
        std::lock_guard<std::mutex> lock(m_framesMutex);
        return m_latestFrames;
    }

private:
    mutable std::mutex m_mutex;
    mutable std::mutex m_callbackMutex;
    mutable std::mutex m_framesMutex;
    std::thread m_thread;
    pw_main_loop *m_loop = nullptr;
    pw_context *m_context = nullptr;
    pw_core *m_core = nullptr;
    pw_stream *m_stream = nullptr;
    spa_hook m_listener{};
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_streaming{false};
    QString m_error;
    FrameCallback m_callback;
    std::vector<float> m_latestFrames;

    void runLoop()
    {
        m_loop = pw_main_loop_new(nullptr);
        if (!m_loop) {
            m_error = QStringLiteral("Falha ao criar o loop PipeWire.");
            m_running = false;
            return;
        }

        pw_properties *props = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio",
            PW_KEY_MEDIA_CATEGORY, "Capture",
            PW_KEY_MEDIA_ROLE, "Music",
            PW_KEY_MEDIA_CLASS, "Stream/Input/Audio",
            PW_KEY_STREAM_CAPTURE_SINK, "true",
            nullptr);

        m_context = pw_context_new(pw_main_loop_get_loop(m_loop), props, 0);
        if (!m_context) {
            m_error = QStringLiteral("Falha ao criar o contexto PipeWire.");
            pw_main_loop_destroy(m_loop);
            m_loop = nullptr;
            m_running = false;
            return;
        }

        m_core = pw_context_connect(m_context, nullptr, 0);
        if (!m_core) {
            m_error = QStringLiteral(
                "Não foi possível conectar ao servidor PipeWire.");
            pw_context_destroy(m_context);
            m_context = nullptr;
            pw_main_loop_destroy(m_loop);
            m_loop = nullptr;
            m_running = false;
            return;
        }

        pw_stream_events events{};
        events.version = PW_VERSION_STREAM_EVENTS;
        events.process = &Impl::onProcess;
        events.state_changed = &Impl::onStateChanged;

        pw_properties *streamProps = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio",
            PW_KEY_MEDIA_CATEGORY, "Capture",
            PW_KEY_MEDIA_ROLE, "Music",
            PW_KEY_MEDIA_CLASS, "Stream/Input/Audio",
            PW_KEY_STREAM_CAPTURE_SINK, "true",
            nullptr);

        m_stream = pw_stream_new(m_core, "Linux2Phone audio capture",
                                 streamProps);
        if (!m_stream) {
            m_error = QStringLiteral("Falha ao criar o stream de áudio.");
            m_running = false;
            return;
        }

        pw_stream_add_listener(m_stream, &m_listener, &events, this);

        std::uint8_t formatBuffer[1024];
        spa_pod_builder builder =
            SPA_POD_BUILDER_INIT(formatBuffer, sizeof(formatBuffer));
        spa_audio_info_raw audioInfo{};
        audioInfo.format = SPA_AUDIO_FORMAT_F32_LE;
        audioInfo.channels = 2;
        audioInfo.rate = 48000;
        audioInfo.flags = SPA_AUDIO_FLAG_UNPOSITIONED;
        audioInfo.position[0] = SPA_AUDIO_CHANNEL_FL;
        audioInfo.position[1] = SPA_AUDIO_CHANNEL_FR;

        const spa_pod *params[1];
        params[0] = spa_format_audio_raw_build(
            &builder, SPA_PARAM_EnumFormat, &audioInfo);

        if (pw_stream_connect(
                m_stream,
                PW_DIRECTION_INPUT,
                PW_ID_ANY,
                static_cast<pw_stream_flags>(
                    PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
                params,
                1) < 0) {
            m_error = QStringLiteral(
                "Falha ao conectar o stream de captura.");
            m_running = false;
            return;
        }

        pw_main_loop_run(m_loop);

        if (m_stream) {
            pw_stream_destroy(m_stream);
            m_stream = nullptr;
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
            pw_main_loop_destroy(m_loop);
            m_loop = nullptr;
        }
    }

    static void onStateChanged(
        void *data,
        enum pw_stream_state,
        enum pw_stream_state state,
        const char *error)
    {
        auto *impl = static_cast<Impl *>(data);
        impl->m_streaming = state == PW_STREAM_STATE_STREAMING;
        if (state == PW_STREAM_STATE_ERROR) {
            impl->m_error = error
                ? QString::fromUtf8(error)
                : QStringLiteral("Erro no stream PipeWire.");
        }
        if (state == PW_STREAM_STATE_STREAMING) {
            impl->m_error.clear();
        }
    }

    static void onProcess(void *data)
    {
        auto *impl = static_cast<Impl *>(data);
        pw_buffer *buffer = pw_stream_dequeue_buffer(impl->m_stream);
        if (!buffer) {
            return;
        }
        if (!buffer->buffer || buffer->buffer->n_datas == 0) {
            pw_stream_queue_buffer(impl->m_stream, buffer);
            return;
        }

        spa_data *dataBlock = &buffer->buffer->datas[0];
        if (!dataBlock->data || !dataBlock->chunk || dataBlock->chunk->size == 0
            || dataBlock->chunk->offset % sizeof(float) != 0
            || dataBlock->chunk->offset > dataBlock->maxsize
            || dataBlock->chunk->size
                > dataBlock->maxsize - dataBlock->chunk->offset) {
            pw_stream_queue_buffer(impl->m_stream, buffer);
            return;
        }

        const std::size_t size = dataBlock->chunk->size;
        const std::size_t offset = dataBlock->chunk->offset;
        const std::size_t floatCount =
            (size / (sizeof(float) * 2)) * 2;
        if (floatCount == 0) {
            pw_stream_queue_buffer(impl->m_stream, buffer);
            return;
        }
        const auto *frames =
            static_cast<const float *>(dataBlock->data) +
            offset / sizeof(float);

        std::vector<float> captured(frames, frames + floatCount);

        {
            std::lock_guard<std::mutex> lock(impl->m_framesMutex);
            impl->m_latestFrames = captured;
        }

        FrameCallback callback;
        {
            std::lock_guard<std::mutex> lock(impl->m_callbackMutex);
            callback = impl->m_callback;
        }
        if (callback) {
            callback(captured);
        }

        pw_stream_queue_buffer(impl->m_stream, buffer);
    }
};

PipeWireCapture::PipeWireCapture()
    : m_impl(std::make_unique<Impl>())
{
}

PipeWireCapture::~PipeWireCapture() = default;

QString PipeWireCapture::start()
{
    return m_impl->start();
}

void PipeWireCapture::stop()
{
    m_impl->stop();
}

bool PipeWireCapture::running() const
{
    return m_impl->running();
}

void PipeWireCapture::setFrameCallback(FrameCallback callback)
{
    m_impl->setFrameCallback(std::move(callback));
}

std::vector<float> PipeWireCapture::latestFrames() const
{
    return m_impl->latestFrames();
}
