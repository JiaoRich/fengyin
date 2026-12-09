#include "ScoreVoiceInput.h"
#include "ScoreSpeechDecoder.h"
#include <array>
#include <atomic>
#include <algorithm>
#include <windows.h>
#include <mmsystem.h>

namespace fengyin::score_demo
{
namespace
{
struct VoiceCapture
{
    static constexpr int sampleRate = 16000;
    static constexpr int samplesPerBuffer = 320;
    struct Buffer
    {
        WAVEHDR header {};
        std::array<int16_t, samplesPerBuffer> samples {};
    };

    ~VoiceCapture()
    {
        if (input)
        {
            waveInReset(input);
            for (auto& buffer : buffers)
                if ((buffer.header.dwFlags & WHDR_PREPARED) != 0)
                    waveInUnprepareHeader(input, &buffer.header, sizeof(WAVEHDR));
            waveInClose(input);
        }
        if (event) CloseHandle(event);
    }

    MMRESULT start()
    {
        WAVEFORMATEX format { WAVE_FORMAT_PCM, 1, sampleRate, 2 * sampleRate, 2, 16, 0 };
        if (!event) return MMSYSERR_ERROR;
        auto status = waveInOpen(&input, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(event), 0, CALLBACK_EVENT);
        if (status != MMSYSERR_NOERROR) return status;
        for (auto& buffer : buffers)
        {
            buffer.header.lpData = reinterpret_cast<char*>(buffer.samples.data());
            buffer.header.dwBufferLength = sizeof(buffer.samples);
            status = waveInPrepareHeader(input, &buffer.header, sizeof(WAVEHDR));
            if (status != MMSYSERR_NOERROR) return status;
            status = waveInAddBuffer(input, &buffer.header, sizeof(WAVEHDR));
            if (status != MMSYSERR_NOERROR) return status;
        }
        return waveInStart(input);
    }

    template <typename Consumer>
    bool drain(Consumer consume, bool finishing)
    {
        for (size_t count = 0; count < buffers.size(); ++count)
        {
            auto& buffer = buffers[nextBuffer];
            if ((buffer.header.dwFlags & WHDR_DONE) == 0) break;
            const auto size = juce::jmin(buffer.samples.size(), size_t(buffer.header.dwBytesRecorded) / sizeof(int16_t));
            if (size != 0) consume(buffer.samples.data(), size);
            if (!finishing)
            {
                buffer.header.dwBytesRecorded = 0;
                if (waveInAddBuffer(input, &buffer.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
                    return false;
            }
            nextBuffer = (nextBuffer + 1) % buffers.size();
        }
        return true;
    }

    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HWAVEIN input = nullptr;
    std::array<Buffer, 32> buffers;
    size_t nextBuffer = 0;
};
}

struct VoiceInput::State final : std::enable_shared_from_this<State>
{
    static constexpr int maxSeconds = 15;
    enum class CaptureResult { pending, finished, unavailable, disconnected };
    struct Session
    {
        std::atomic_bool finishing { false }, cancelled { false };
        // One writer and one reader. A published prefix is immutable, so the
        // decoder can lag behind a cold start without blocking the microphone.
        std::array<int16_t, VoiceCapture::sampleRate * (maxSeconds + 1)> audio {};
        std::atomic<size_t> written { 0 };
        std::atomic<CaptureResult> result { CaptureResult::pending };
        juce::WaitableEvent audioAvailable;
    };

    explicit State(Report callback) : report(std::move(callback)) {}

    ~State()
    {
        reset();
        captureWorker.removeAllJobs(true, 4000);
        decoderWorker.removeAllJobs(true, 4000);
    }

    void prepare()
    {
        if (prepared) return;
        prepared = true;
        decoderWorker.addJob([this] { loadDecoder(); });
    }

    void start(juce::String id)
    {
        reset();
        active = id;
        const auto pending = session = std::make_shared<Session>();
        const auto weak = weak_from_this();
        captureWorker.addJob([weak, id, pending] { capture(weak, id, *pending); });
        decoderWorker.addJob([this, weak, id, pending] { recognise(weak, id, *pending); });
        juce::Timer::callAfterDelay(maxSeconds * 1000, [weak, id]
        {
            if (auto owner = weak.lock()) owner->release(id);
        });
    }

    void release(const juce::String& id)
    {
        if (id == active && session && !session->finishing.exchange(true))
        {
            session->audioAvailable.signal();
            report(id, "finishing", {}, {});
        }
    }

    void cancel(const juce::String& id)
    {
        if (active == id) reset();
    }

private:
    static void post(const std::weak_ptr<State>& weak, const juce::String& id,
                     const char* phase, juce::String text = {}, juce::String notice = {})
    {
        juce::MessageManager::callAsync([weak, id, phase, text, notice]
        {
            if (auto owner = weak.lock(); owner && owner->active == id)
            {
                const auto status = juce::String(phase);
                if (status != "started" && status != "partial") owner->reset();
                else if (status == "started" && owner->session->finishing) return;
                owner->report(id, status, text, notice);
            }
        });
    }

    static void capture(const std::weak_ptr<State>& weak, const juce::String& id, Session& pending)
    {
        if (pending.cancelled || pending.finishing)
        {
            pending.result = CaptureResult::finished;
            pending.audioAvailable.signal();
            return;
        }

        VoiceCapture input;
        if (input.start() != MMSYSERR_NOERROR)
        {
            pending.result = CaptureResult::unavailable;
            pending.audioAvailable.signal();
            return;
        }
        bool started = false;
        auto deliver = [&](const int16_t* data, size_t size)
        {
            const auto offset = pending.written.load(std::memory_order_relaxed);
            size = juce::jmin(size, pending.audio.size() - offset);
            std::copy_n(data, size, pending.audio.data() + offset);
            pending.written.store(offset + size, std::memory_order_release);
            if (!started)
            {
                started = true;
                post(weak, id, "started");
            }
            pending.audioAvailable.signal();
        };

        auto result = CaptureResult::finished;
        while (!pending.cancelled)
        {
            const bool finishing = pending.finishing;
            if (finishing && waveInReset(input.input) != MMSYSERR_NOERROR)
            {
                result = CaptureResult::disconnected;
                break;
            }
            if (!input.drain(deliver, finishing))
            {
                result = CaptureResult::disconnected;
                break;
            }
            if (finishing) break;
            if (WaitForSingleObject(input.event, 25) == WAIT_FAILED)
            {
                result = CaptureResult::disconnected;
                break;
            }
        }
        pending.result.store(result, std::memory_order_release);
        pending.audioAvailable.signal();
    }

    bool loadDecoder()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        if (decoder && decoder->ready()) return true;
        const auto directory = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile("components").getChildFile("ScoreSpeech");
        const auto model = directory.getChildFile("model.int8.onnx");
        const auto tokens = directory.getChildFile("tokens.txt");
        if (!model.existsAsFile() || !tokens.existsAsFile()) return false;
        decoder = std::make_unique<SpeechDecoder>(model.getFullPathName().toStdString(),
                                                  tokens.getFullPathName().toStdString());
        return decoder->ready();
    }

    void recognise(const std::weak_ptr<State>& weak, const juce::String& id, Session& pending)
    {
        if (pending.cancelled) return;
        if (!loadDecoder() || !decoder->start())
        {
            pending.cancelled = true;
            post(weak, id, "error", {}, juce::String::fromUTF8("语音识别组件暂不可用，请重试"));
            return;
        }

        // A short silence pad gives the streaming front end left context
        // when the first syllable is already present in the first packet.
        const std::array<float, VoiceCapture::sampleRate / 5> leadIn {};
        decoder->accept(leadIn.data(), static_cast<int>(leadIn.size()), VoiceCapture::sampleRate);
        size_t offset = 0;
        std::string last;
        while (!pending.cancelled)
        {
            const auto captureResult = pending.result.load(std::memory_order_acquire);
            if (captureResult == CaptureResult::unavailable || captureResult == CaptureResult::disconnected)
            {
                const auto message = captureResult == CaptureResult::unavailable
                    ? "麦克风不可用，请检查连接和系统权限" : "麦克风已断开，请重试";
                post(weak, id, "error", {}, juce::String::fromUTF8(message));
                return;
            }

            const auto available = pending.written.load(std::memory_order_acquire);
            while (offset < available && !pending.cancelled)
            {
                std::array<float, 4 * VoiceCapture::samplesPerBuffer> samples;
                const auto length = juce::jmin(samples.size(), available - offset);
                for (size_t i = 0; i < length; ++i)
                    samples[i] = pending.audio[offset + i] * (1.f / 32768.f);
                decoder->accept(samples.data(), static_cast<int>(length), VoiceCapture::sampleRate);
                offset += length;
            }
            if (pending.cancelled) return;
            if (captureResult == CaptureResult::finished)
            {
                const auto recognized = offset == 0 ? std::string() : decoder->finish(VoiceCapture::sampleRate);
                auto text = juce::String::fromUTF8(recognized.c_str()).trim();
                if (text.isEmpty()) post(weak, id, "empty", {}, juce::String::fromUTF8("没听清，请再说一次"));
                else post(weak, id, "done", std::move(text));
                return;
            }
            auto next = decoder->decode();
            if (!next.empty() && next != last)
            {
                last = std::move(next);
                post(weak, id, "partial", juce::String::fromUTF8(last.c_str()));
            }
            pending.audioAvailable.wait(40);
        }
    }

    void reset()
    {
        active.clear();
        if (session)
        {
            session->cancelled = true;
            session->audioAvailable.signal();
        }
        session.reset();
    }

    Report report;
    juce::String active;
    std::shared_ptr<Session> session;
    std::unique_ptr<SpeechDecoder> decoder;
    bool prepared = false;
    juce::ThreadPool captureWorker { 1 };
    juce::ThreadPool decoderWorker { 1 };
};

VoiceInput::VoiceInput(Report report) : state(std::make_shared<State>(std::move(report))) {}
VoiceInput::~VoiceInput() = default;
void VoiceInput::prepare() { state->prepare(); }
void VoiceInput::start(juce::String id) { state->start(std::move(id)); }
void VoiceInput::release(const juce::String& id) { state->release(id); }
void VoiceInput::cancel(const juce::String& id) { state->cancel(id); }
}
