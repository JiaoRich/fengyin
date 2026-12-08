#include "ScoreVoiceInput.h"
#include "ScoreSpeechDecoder.h"
#include <array>
#include <atomic>
#include <windows.h>
#include <mmsystem.h>

namespace fengyin::score_demo
{
namespace
{
struct VoiceCapture
{
    static constexpr int sampleRate = 16000;
    static constexpr int samplesPerBuffer = 640;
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

    bool feed(SpeechDecoder& decoder, bool finishing)
    {
        for (size_t count = 0; count < buffers.size(); ++count)
        {
            auto& buffer = buffers[nextBuffer];
            if ((buffer.header.dwFlags & WHDR_DONE) == 0) break;
            std::array<float, samplesPerBuffer> samples;
            const auto size = juce::jmin(samples.size(), size_t(buffer.header.dwBytesRecorded) / sizeof(int16_t));
            for (size_t i = 0; i < size; ++i) samples[i] = buffer.samples[i] * (1.f / 32768.f);
            decoder.accept(samples.data(), static_cast<int>(size), sampleRate);
            if (!finishing && waveInAddBuffer(input, &buffer.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
                return false;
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
    struct Session
    {
        std::atomic_bool finishing { false }, cancelled { false };
    };

    explicit State(Report callback) : report(std::move(callback)) {}

    ~State()
    {
        reset();
        worker.removeAllJobs(true, 4000);
    }

    void start(juce::String id)
    {
        reset();
        active = id;
        const auto pending = session = std::make_shared<Session>();
        const auto weak = weak_from_this();
        worker.addJob([this, weak, id, pending] { recognise(weak, id, *pending); });
        juce::Timer::callAfterDelay(15000, [weak, id]
        {
            if (auto owner = weak.lock()) owner->release(id);
        });
    }

    void release(const juce::String& id)
    {
        if (id == active && session && !session->finishing.exchange(true))
            report(id, "finishing", {}, {});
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

    void recognise(const std::weak_ptr<State>& weak, const juce::String& id, const Session& pending)
    {
        if (pending.cancelled || pending.finishing)
        {
            post(weak, id, "empty", {}, juce::String::fromUTF8("请按住说话"));
            return;
        }
        const auto directory = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getSiblingFile("components").getChildFile("ScoreSpeech");
        const auto model = directory.getChildFile("model.int8.onnx");
        const auto tokens = directory.getChildFile("tokens.txt");
        if (!model.existsAsFile() || !tokens.existsAsFile())
        {
            post(weak, id, "error", {}, juce::String::fromUTF8("语音识别组件缺失，仍可输入歌名"));
            return;
        }
        VoiceCapture capture;
        if (capture.start() != MMSYSERR_NOERROR)
        {
            post(weak, id, "error", {}, juce::String::fromUTF8("麦克风不可用，请检查连接和系统权限"));
            return;
        }
        post(weak, id, "started");
        if (!decoder) decoder = std::make_unique<SpeechDecoder>(model.getFullPathName().toStdString(),
                                                                 tokens.getFullPathName().toStdString());
        if (!decoder->start())
        {
            post(weak, id, "error", {}, juce::String::fromUTF8("语音识别暂不可用，请重试"));
            return;
        }

        std::string last;
        while (!pending.cancelled)
        {
            const bool finishing = pending.finishing.load();
            if (finishing) waveInReset(capture.input);
            if (!capture.feed(*decoder, finishing))
            {
                post(weak, id, "error", {}, juce::String::fromUTF8("麦克风已断开，请重试"));
                return;
            }
            if (finishing)
            {
                auto text = juce::String::fromUTF8(decoder->finish(VoiceCapture::sampleRate).c_str()).trim();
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
            if (WaitForSingleObject(capture.event, 45) == WAIT_FAILED)
            {
                post(weak, id, "error", {}, juce::String::fromUTF8("麦克风已断开，请重试"));
                return;
            }
        }
    }

    void reset()
    {
        active.clear();
        if (session) session->cancelled = true;
        session.reset();
    }

    Report report;
    juce::String active;
    std::shared_ptr<Session> session;
    std::unique_ptr<SpeechDecoder> decoder;
    juce::ThreadPool worker { 1 };
};

VoiceInput::VoiceInput(Report report) : state(std::make_shared<State>(std::move(report))) {}
VoiceInput::~VoiceInput() = default;
void VoiceInput::start(juce::String id) { state->start(std::move(id)); }
void VoiceInput::release(const juce::String& id) { state->release(id); }
void VoiceInput::cancel(const juce::String& id) { state->cancel(id); }
}
