#include "speech_backend.hpp"
#import <AVFoundation/AVFoundation.h>
#include <atomic>
#include <cmath>

// The delegate does not hold a C++ object. Late notifications for a stopped
// utterance cannot change the status of the next one.
@interface EccUtteranceObserver : NSObject <AVSpeechSynthesizerDelegate>
@property(atomic, strong) AVSpeechUtterance *current;
@property(atomic, assign) BOOL paused;
@end
@implementation EccUtteranceObserver
- (void)speechSynthesizer:(AVSpeechSynthesizer *)sender
    didFinishSpeechUtterance:(AVSpeechUtterance *)utterance {
    if (self.current == utterance)
        self.current = nil;
}
- (void)speechSynthesizer:(AVSpeechSynthesizer *)sender
    didCancelSpeechUtterance:(AVSpeechUtterance *)utterance {
    if (self.current == utterance)
        self.current = nil;
}
- (void)speechSynthesizer:(AVSpeechSynthesizer *)sender
    didPauseSpeechUtterance:(AVSpeechUtterance *)utterance {
    if (self.current == utterance)
        self.paused = YES;
}
- (void)speechSynthesizer:(AVSpeechSynthesizer *)sender
    didContinueSpeechUtterance:(AVSpeechUtterance *)utterance {
    if (self.current == utterance)
        self.paused = NO;
}
@end

namespace e::rt::speech {
namespace {
struct Collector {
    Mono mono;
    QMutex lock;
    std::atomic<bool> done{false};
    bool failed = false;
    void consume(AVAudioBuffer *buffer) {
        QMutexLocker guard(&lock);
        if (done)
            return;
        if (![buffer isKindOfClass:[AVAudioPCMBuffer class]]) {
            failed = true;
            done = true;
            return;
        }
        AVAudioPCMBuffer *pcm = (AVAudioPCMBuffer *)buffer;
        if (!pcm.frameLength) {
            done = true;
            return;
        }
        auto frequency = pcm.format.sampleRate;
        if (!(frequency >= 1000 && frequency <= 192000) || (mono.rate && mono.rate != qRound(frequency)) ||
            pcm.frameLength > unsigned((maxSamples - mono.samples.size()) / 2) ||
            !pcm.format.channelCount) {
            failed = true;
            done = true;
            return;
        }
        mono.rate = qRound(frequency);
        auto f = pcm.floatChannelData;
        auto s = pcm.int16ChannelData;
        auto i = pcm.int32ChannelData;
        if (!f && !s && !i) {
            failed = true;
            done = true;
            return;
        }
        const int size = mono.samples.size();
        mono.samples.resize(size + int(pcm.frameLength) * 2);
        auto dest = mono.samples.data() + size;
        auto step = pcm.stride;
        for (AVAudioFrameCount n = 0; n < pcm.frameLength; ++n) {
            auto at = n * step;
            double sample = f ? double(f[0][at]) * 32768. : s ? s[0][at] : i[0][at] / 65536.;
            if (!std::isfinite(sample))
                sample = 0;
            qToLittleEndian<qint16>(qint16(qRound(qBound(-32768., sample, 32767.))), dest + 2 * n);
        }
    }
};

class AppleSpeech final : public Engine {
    AVSpeechSynthesizer *speaker = [[AVSpeechSynthesizer alloc] init];
    EccUtteranceObserver *observer = [[EccUtteranceObserver alloc] init];
    AVSpeechSynthesisVoice *voice = nil;
    QMap<QString, QString> names;

    AVSpeechUtterance *utterance(const QString &text) const {
        auto phrase = [AVSpeechUtterance speechUtteranceWithString:text.toNSString()];
        phrase.voice = voice;
        float middle = AVSpeechUtteranceDefaultSpeechRate;
        float range = rate < 0 ? middle - AVSpeechUtteranceMinimumSpeechRate
                               : AVSpeechUtteranceMaximumSpeechRate - middle;
        phrase.rate = middle + range * (rate / 10.f);
        phrase.volume = volume / 100.f;
        return phrase;
    }

public:
    AppleSpeech() {
        @autoreleasepool {
            speaker.delegate = observer;
            if (!speaker)
                return;
            for (AVSpeechSynthesisVoice *v in [AVSpeechSynthesisVoice speechVoices]) {
                if (![v.identifier hasPrefix:@"com.apple."])
                    continue;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
                if (@available(macOS 14.0, *)) {
                    if (v.voiceTraits & (AVSpeechSynthesisVoiceTraitIsPersonalVoice |
                                         AVSpeechSynthesisVoiceTraitIsNoveltyVoice))
                        continue;
                }
#endif
                auto name = QString::fromNSString(v.name);
                if (names.contains(name))
                    name += " (" + QString::fromNSString(v.language) + ")";
                if (names.contains(name))
                    name += " " + QString::number(int(v.quality));
                if (names.contains(name) || name.isEmpty())
                    continue;
                names[name] = QString::fromNSString(v.identifier);
                if (!voice || ([v.language hasPrefix:@"zh"] && ![voice.language hasPrefix:@"zh"]))
                    voice = v;
            }
        }
    }
    ~AppleSpeech() override {
        @autoreleasepool {
            speaker.delegate = nil;
            if (speaker.isSpeaking)
                [speaker stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
        }
    }
    QStringList voices() const override { return names.keys(); }
    bool select(const QString &name) override {
        @autoreleasepool {
            if (!names.contains(name))
                return false;
            auto found = [AVSpeechSynthesisVoice voiceWithIdentifier:names.value(name).toNSString()];
            if (!found)
                return false;
            voice = found;
            return true;
        }
    }
    bool say(const QString &text) override {
        @autoreleasepool {
            if (!voice)
                return false;
            observer.paused = NO;
            observer.current = utterance(text);
            [speaker speakUtterance:observer.current];
            return true;
        }
    }
    State state() const override {
        if (!observer.current)
            return State::Idle;
        return observer.paused ? State::Paused : State::Speaking;
    }
    bool control(int op) override {
        @autoreleasepool {
            switch (op) {
                case 0: {
                    if (![speaker stopSpeakingAtBoundary:AVSpeechBoundaryImmediate])
                        return false;
                    observer.current = nil;
                    return true;
                }
                case 1:
                    return [speaker pauseSpeakingAtBoundary:AVSpeechBoundaryImmediate];
                case 2:
                    return [speaker continueSpeaking];
                default:
                    return false;
            }
        }
    }
    Mono render(const QString &text) override {
        @autoreleasepool {
            if (!voice)
                return {};
            if (@available(macOS 10.15, *)) {
                auto renderer = [[AVSpeechSynthesizer alloc] init];
                if (!renderer)
                    return {};
                auto data = std::make_shared<Collector>();
                [renderer writeUtterance:utterance(text)
                        toBufferCallback:^(AVAudioBuffer *buffer) {
                          data->consume(buffer);
                        }];
                QElapsedTimer timer;
                timer.start();
                while (!data->done && timer.elapsed() < 120000) {
                    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
                    QThread::msleep(3);
                }
                if (!data->done || data->failed) {
                    [renderer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
                    return {};
                }
                return data->mono;
            }
            return {};
        }
    }
};
} // namespace
std::unique_ptr<Engine> localEngine() {
    return std::make_unique<AppleSpeech>();
}
} // namespace e::rt::speech
