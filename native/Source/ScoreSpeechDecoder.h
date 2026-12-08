#pragma once

#include <sherpa-onnx/c-api/c-api.h>
#include <memory>
#include <string>
#include <vector>

namespace fengyin::score_demo
{
class SpeechDecoder final
{
    using Recognizer = std::unique_ptr<const SherpaOnnxOnlineRecognizer,
                                        decltype(&SherpaOnnxDestroyOnlineRecognizer)>;
    using Stream = std::unique_ptr<const SherpaOnnxOnlineStream,
                                    decltype(&SherpaOnnxDestroyOnlineStream)>;
    using Result = std::unique_ptr<const SherpaOnnxOnlineRecognizerResult,
                                    decltype(&SherpaOnnxDestroyOnlineRecognizerResult)>;

public:
    SpeechDecoder(const std::string& model, const std::string& tokens)
        : recognizer(create(model, tokens), &SherpaOnnxDestroyOnlineRecognizer),
          stream(nullptr, &SherpaOnnxDestroyOnlineStream)
    {
    }

    bool ready() const { return recognizer != nullptr; }

    bool start()
    {
        stream.reset(recognizer ? SherpaOnnxCreateOnlineStream(recognizer.get()) : nullptr);
        return stream != nullptr;
    }

    void accept(const float* samples, int frames, int rate)
    {
        if (frames > 0)
            SherpaOnnxOnlineStreamAcceptWaveform(stream.get(), rate, samples, frames);
    }

    std::string decode()
    {
        if (!SherpaOnnxIsOnlineStreamReady(recognizer.get(), stream.get()))
            return {};
        while (SherpaOnnxIsOnlineStreamReady(recognizer.get(), stream.get()))
            SherpaOnnxDecodeOnlineStream(recognizer.get(), stream.get());
        return text();
    }

    std::string finish(int rate)
    {
        // The streaming encoder needs tail context even when the user releases at the last syllable.
        const std::vector<float> tail(static_cast<size_t>(rate) * 7 / 10, 0.0f);
        accept(tail.data(), static_cast<int>(tail.size()), rate);
        SherpaOnnxOnlineStreamInputFinished(stream.get());
        decode();
        return text();
    }

private:
    static const SherpaOnnxOnlineRecognizer* create(const std::string& model, const std::string& tokens)
    {
        SherpaOnnxOnlineRecognizerConfig config{};
        config.feat_config.sample_rate = 16000;
        config.feat_config.feature_dim = 80;
        config.model_config.zipformer2_ctc.model = model.c_str();
        config.model_config.tokens = tokens.c_str();
        config.model_config.num_threads = 1;
        config.model_config.provider = "cpu";
        config.decoding_method = "greedy_search";
        return SherpaOnnxCreateOnlineRecognizer(&config);
    }

    std::string text() const
    {
        Result result(SherpaOnnxGetOnlineStreamResult(recognizer.get(), stream.get()),
                      &SherpaOnnxDestroyOnlineRecognizerResult);
        return result && result->text ? result->text : "";
    }

    Recognizer recognizer;
    Stream stream;
};
}
