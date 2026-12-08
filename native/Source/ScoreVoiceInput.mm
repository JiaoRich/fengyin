#include "ScoreVoiceInput.h"
#include "ScoreSpeechDecoder.h"
#import <AVFoundation/AVFoundation.h>
#include <atomic>
#include <cstring>

namespace fengyin::score_demo
{
namespace
{
struct Capture final
{
    explicit Capture(int rate) : sampleRate(rate) {}

    void write(const float* data, int frames)
    {
        int start1, size1, start2, size2;
        fifo.prepareToWrite(frames, start1, size1, start2, size2);
        if (size1 > 0)
            std::memcpy(samples.data() + start1, data, static_cast<size_t>(size1) * sizeof(float));
        if (size2 > 0)
            std::memcpy(samples.data() + start2, data + size1, static_cast<size_t>(size2) * sizeof(float));
        fifo.finishedWrite(size1 + size2);
    }

    bool feed(SpeechDecoder& decoder)
    {
        int start1, size1, start2, size2;
        fifo.prepareToRead(4096, start1, size1, start2, size2);
        if (size1 + size2 == 0)
            return false;
        decoder.accept(samples.data() + start1, size1, sampleRate);
        decoder.accept(samples.data() + start2, size2, sampleRate);
        fifo.finishedRead(size1 + size2);
        return true;
    }

    const int sampleRate;
    std::atomic_bool finished = false;
    std::atomic_bool cancelled = false;

private:
    // Single producer (the input tap) and single consumer (the recognition worker).
    static constexpr int capacity = 1 << 18;
    juce::AbstractFifo fifo { capacity };
    std::vector<float> samples = std::vector<float>(capacity);
};

juce::File modelDirectory()
{
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile)
        .getParentDirectory().getParentDirectory().getChildFile("Resources").getChildFile("ScoreSpeech");
}
}

struct VoiceInput::State final : std::enable_shared_from_this<State>
{
    explicit State(Report callback) : report(std::move(callback)) {}
    ~State()
    {
        reset();
        worker.removeAllJobs(true, 4000);
    }

    void start(juce::String id)
    {
        reset();
        active = std::move(id);
        const auto status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
        if (status == AVAuthorizationStatusAuthorized)
        {
            openMicrophone();
            return;
        }
        if (status != AVAuthorizationStatusNotDetermined)
        {
            complete("error", {}, juce::String::fromUTF8("请在系统设置中允许使用麦克风"));
            return;
        }

        id = active;
        const auto weak = weak_from_this();
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted)
        {
            juce::MessageManager::callAsync([weak, id, granted]
            {
                if (auto self = weak.lock(); self && self->active == id)
                    self->complete(granted ? "idle" : "error", {}, juce::String::fromUTF8(
                        granted ? "麦克风已就绪，请按住说话" : "请在系统设置中允许使用麦克风"));
            });
        }];
    }

    void release(const juce::String& id)
    {
        if (active.isEmpty() || id != active)
            return;
        if (!capture)
        {
            complete("idle", {}, {});
            return;
        }

        if (capture->finished.load())
            return;
        stopRecording();
        capture->finished = true;
        report(active, "finishing", {}, {});
    }

    void cancel(const juce::String& id)
    {
        if (active == id)
            reset();
    }

private:
    void openMicrophone()
    {
        const auto dir = modelDirectory();
        const auto model = dir.getChildFile("model.int8.onnx");
        const auto tokens = dir.getChildFile("tokens.txt");
        if (!model.existsAsFile() || !tokens.existsAsFile())
        {
            complete("error", {}, juce::String::fromUTF8("语音识别组件缺失，仍可输入歌名"));
            return;
        }

        engine = [AVAudioEngine new];
        @try
        {
            auto* input = engine.inputNode;
            auto* format = [input outputFormatForBus:0];
            if (input == nil || format.sampleRate < 8000 || format.channelCount == 0)
            {
                complete("error", {}, juce::String::fromUTF8("未找到可用的麦克风"));
                return;
            }
            capture = std::make_shared<Capture>(juce::roundToInt(format.sampleRate));
            const auto audio = capture;
            [input installTapOnBus:0 bufferSize:1024 format:format
                            block:^(AVAudioPCMBuffer* buffer, AVAudioTime*)
            {
                if (buffer.floatChannelData != nullptr)
                    audio->write(buffer.floatChannelData[0], static_cast<int>(buffer.frameLength));
            }];
            tapped = true;
            [engine prepare];
            if (![engine startAndReturnError:nil])
            {
                complete("error", {}, juce::String::fromUTF8("麦克风无法启动，请重试"));
                return;
            }
        }
        @catch (NSException*)
        {
            complete("error", {}, juce::String::fromUTF8("麦克风暂不可用，请重试"));
            return;
        }

        const auto id = active;
        const auto weak = weak_from_this();
        const auto audio = capture;
        worker.addJob([this, weak, id, audio, model, tokens]
        {
            if (audio->cancelled)
                return;
            if (!decoder)
                decoder = std::make_unique<SpeechDecoder>(model.getFullPathName().toStdString(),
                                                           tokens.getFullPathName().toStdString());
            if (!decoder->start())
            {
                post(weak, id, "error", {}, juce::String::fromUTF8("语音识别暂不可用，请重试"));
                return;
            }

            std::string last;
            while (!audio->cancelled)
            {
                if (audio->feed(*decoder))
                {
                    auto next = decoder->decode();
                    if (!next.empty() && next != last)
                    {
                        last = std::move(next);
                        post(weak, id, "partial", juce::String::fromUTF8(last.c_str()), {});
                    }
                }
                else if (audio->finished)
                {
                    while (audio->feed(*decoder)) {}
                    auto text = juce::String::fromUTF8(decoder->finish(audio->sampleRate).c_str()).trim();
                    const bool empty = text.isEmpty();
                    post(weak, id, empty ? "empty" : "done", std::move(text),
                         empty ? juce::String::fromUTF8("没听清，请再说一次") : juce::String{});
                    return;
                }
                else
                    juce::Thread::sleep(12);
            }
        });
        report(id, "started", {}, {});
        juce::Timer::callAfterDelay(15000, [weak, id]
        {
            if (auto self = weak.lock())
                self->release(id);
        });
    }

    static void post(std::weak_ptr<State> weak, juce::String id,
                     juce::String phase, juce::String text, juce::String hint)
    {
        juce::MessageManager::callAsync([weak, id, phase, text, hint]
        {
            if (auto self = weak.lock(); self && self->active == id)
            {
                if (phase == "partial")
                    self->report(id, phase, text, {});
                else
                    self->complete(phase, text, hint);
            }
        });
    }

    void complete(juce::String phase, juce::String text, juce::String notice)
    {
        const auto id = active;
        reset();
        report(id, phase, text, notice);
    }

    void stopRecording()
    {
        [engine stop];
        if (tapped)
            [engine.inputNode removeTapOnBus:0];
        tapped = false;
        engine = nil;
    }

    void reset()
    {
        active.clear();
        if (capture)
            capture->cancelled = true;
        stopRecording();
        capture.reset();
    }

    Report report;
    juce::String active;
    bool tapped = false;
    AVAudioEngine* engine = nil;
    std::shared_ptr<Capture> capture;
    // The decoder is only used by the single recognition worker.
    std::unique_ptr<SpeechDecoder> decoder;
    juce::ThreadPool worker { 1 };
};

VoiceInput::VoiceInput(Report report) : state(std::make_shared<State>(std::move(report))) {}
VoiceInput::~VoiceInput() = default;
void VoiceInput::start(juce::String id) { state->start(std::move(id)); }
void VoiceInput::release(const juce::String& id) { state->release(id); }
void VoiceInput::cancel(const juce::String& id) { state->cancel(id); }
}
