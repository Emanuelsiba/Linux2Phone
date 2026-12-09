#include "PipeWirePlayback.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <thread>

#include "shared/common/AudioConfig.h"

class PipeWirePlayback::Impl
{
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
        if (m_running.load()) {
            return {};
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }

        m_error.clear();
        m_running = true;
        m_thread = std::thread([this]() { runLoop(); });

        for (int elapsed = 0; elapsed < 200 && m_running.load(); ++elapsed) {
            if (m_streaming.load()) {
                return {};
            }
            if (!m_error.isEmpty()) {
                stop();
                return m_error;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        if (!m_streaming.load()) {
            if (m_error.isEmpty()) {
                m_error = QStringLiteral(
                    "Não foi possível iniciar a reprodução PipeWire.");
            }
            const QString error = m_error;
            stop();
            return error;
        }
        return m_error;
    }

    void stop()
    {
        m_running = false;
        if (m_loop) {
            pw_main_loop_quit(m_loop);
        }
        if (m_thread.joinable()
            && m_thread.get_id() != std::this_thread::get_id()) {
            m_thread.join();
        }
        m_streaming = false;
        std::lock_guard<std::mutex> lock(m_samplesMutex);
        m_samples.clear();
    }

    bool running() const
    {
        return m_running.load() && m_streaming.load();
    }

    void pushSamples(std::span<const float> samples)
    {
        constexpr std::size_t maximumSamples =
            linux2phone::AudioConfig::sampleRate
            * linux2phone::AudioConfig::channels / 2;
        std::lock_guard<std::mutex> lock(m_samplesMutex);
        m_samples.insert(m_samples.end(), samples.begin(), samples.end());
        while (m_samples.size() > maximumSamples) {
            m_samples.pop_front();
        }
    }

private:
    pw_main_loop *m_loop = nullptr;
    pw_context *m_context = nullptr;
    pw_core *m_core = nullptr;
    pw_stream *m_stream = nullptr;
    spa_hook m_listener{};
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_streaming{false};
    QString m_error;
    std::thread m_thread;
    std::mutex m_samplesMutex;
    std::deque<float> m_samples;

    void runLoop()
    {
        m_loop = pw_main_loop_new(nullptr);
        if (!m_loop) {
            m_error = QStringLiteral("Falha ao criar o loop PipeWire.");
            m_running = false;
            return;
        }

        m_context = pw_context_new(pw_main_loop_get_loop(m_loop), nullptr, 0);
        if (!m_context) {
            m_error = QStringLiteral("Falha ao criar o contexto PipeWire.");
            cleanup();
            return;
        }

        m_core = pw_context_connect(m_context, nullptr, 0);
        if (!m_core) {
            m_error = QStringLiteral(
                "Não foi possível conectar ao servidor PipeWire.");
            cleanup();
            return;
        }

        pw_properties *properties = pw_properties_new(
            PW_KEY_MEDIA_TYPE, "Audio",
            PW_KEY_MEDIA_CATEGORY, "Playback",
            PW_KEY_MEDIA_ROLE, "Music",
            PW_KEY_MEDIA_CLASS, "Stream/Output/Audio",
            nullptr);
        m_stream = pw_stream_new(m_core, "Linux2Phone audio playback", properties);
        if (!m_stream) {
            m_error = QStringLiteral("Falha ao criar o stream PipeWire.");
            cleanup();
            return;
        }

        pw_stream_events events{};
        events.version = PW_VERSION_STREAM_EVENTS;
        events.process = &Impl::onProcess;
        events.state_changed = &Impl::onStateChanged;
        pw_stream_add_listener(m_stream, &m_listener, &events, this);

        std::uint8_t formatBuffer[1024];
        spa_pod_builder builder =
            SPA_POD_BUILDER_INIT(formatBuffer, sizeof(formatBuffer));
        spa_audio_info_raw audioInfo{};
        audioInfo.format = SPA_AUDIO_FORMAT_F32_LE;
        audioInfo.channels = linux2phone::AudioConfig::channels;
        audioInfo.rate = linux2phone::AudioConfig::sampleRate;
        audioInfo.flags = SPA_AUDIO_FLAG_UNPOSITIONED;
        audioInfo.position[0] = SPA_AUDIO_CHANNEL_FL;
        audioInfo.position[1] = SPA_AUDIO_CHANNEL_FR;
        const spa_pod *params[1] = {
            spa_format_audio_raw_build(
                &builder, SPA_PARAM_EnumFormat, &audioInfo)
        };

        if (pw_stream_connect(
                m_stream,
                PW_DIRECTION_OUTPUT,
                PW_ID_ANY,
                static_cast<pw_stream_flags>(
                    PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
                params,
                1) < 0) {
            m_error = QStringLiteral("Falha ao conectar a saída PipeWire.");
            cleanup();
            return;
        }

        pw_main_loop_run(m_loop);
        cleanup();
    }

    void cleanup()
    {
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
        m_streaming = false;
        m_running = false;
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
    }

    static void onProcess(void *data)
    {
        auto *impl = static_cast<Impl *>(data);
        pw_buffer *buffer = pw_stream_dequeue_buffer(impl->m_stream);
        if (!buffer || !buffer->buffer || buffer->buffer->n_datas == 0) {
            return;
        }

        spa_data *dataBlock = &buffer->buffer->datas[0];
        if (!dataBlock->data || !dataBlock->chunk) {
            pw_stream_queue_buffer(impl->m_stream, buffer);
            return;
        }

        const std::size_t frameCapacity =
            dataBlock->maxsize
            / (sizeof(float) * linux2phone::AudioConfig::channels);
        const std::size_t requestedFrames = buffer->requested > 0
            ? static_cast<std::size_t>(buffer->requested)
            : frameCapacity;
        const std::size_t frames = std::min(requestedFrames, frameCapacity);
        auto *output = static_cast<float *>(dataBlock->data);
        const std::size_t sampleCount =
            frames * linux2phone::AudioConfig::channels;
        {
            std::lock_guard<std::mutex> lock(impl->m_samplesMutex);
            for (std::size_t index = 0; index < sampleCount; ++index) {
                if (impl->m_samples.empty()) {
                    output[index] = 0.0F;
                } else {
                    output[index] = impl->m_samples.front();
                    impl->m_samples.pop_front();
                }
            }
        }

        dataBlock->chunk->offset = 0;
        dataBlock->chunk->size =
            static_cast<std::uint32_t>(sampleCount * sizeof(float));
        dataBlock->chunk->stride =
            static_cast<std::int32_t>(
                sizeof(float) * linux2phone::AudioConfig::channels);
        buffer->size = frames;
        pw_stream_queue_buffer(impl->m_stream, buffer);
    }
};

PipeWirePlayback::PipeWirePlayback()
    : m_impl(std::make_unique<Impl>())
{
}

PipeWirePlayback::~PipeWirePlayback() = default;

QString PipeWirePlayback::start()
{
    return m_impl->start();
}

void PipeWirePlayback::stop()
{
    m_impl->stop();
}

bool PipeWirePlayback::running() const
{
    return m_impl->running();
}

void PipeWirePlayback::pushSamples(std::span<const float> interleavedSamples)
{
    m_impl->pushSamples(interleavedSamples);
}
