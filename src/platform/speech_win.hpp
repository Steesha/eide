#pragma once
#include "speech_backend.hpp"
#include <qt_windows.h>
#include <sapi.h>

namespace e::rt::speech {
namespace {
template <class T> struct Com {
    T *ptr = nullptr;
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    ~Com() {
        if (ptr)
            ptr->Release();
    }
    T *operator->() const { return ptr; }
    bool create(REFCLSID cls, REFIID iid) {
        return SUCCEEDED(
            CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, iid, reinterpret_cast<void **>(&ptr)));
    }
};
struct Apartment {
    HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    }
};
QString attribute(ISpDataKey *key, LPCWSTR name) {
    wchar_t *value = nullptr;
    if (FAILED(key->GetStringValue(name, &value)))
        return {};
    auto result = QString::fromWCharArray(value);
    CoTaskMemFree(value);
    return result;
}

class WindowsSpeech final : public Engine {
    using Token = std::shared_ptr<Com<ISpObjectToken>>;
    Apartment apartment;
    Com<ISpVoice> voice;
    QMap<QString, Token> names;
    Token selected;
    bool paused = false;
    bool configure(ISpVoice *v) const {
        return selected && SUCCEEDED(v->SetVoice(selected->ptr)) &&
               SUCCEEDED(v->SetVolume(USHORT(volume))) && SUCCEEDED(v->SetRate(rate));
    }

public:
    WindowsSpeech() {
        if (FAILED(apartment.initialized) && apartment.initialized != RPC_E_CHANGED_MODE)
            return;
        Com<ISpObjectTokenCategory> category;
        Com<IEnumSpObjectTokens> tokens;
        if (!category.create(CLSID_SpObjectTokenCategory, IID_ISpObjectTokenCategory) ||
            FAILED(category->SetId(SPCAT_VOICES, FALSE)) ||
            FAILED(category->EnumTokens(nullptr, nullptr, &tokens.ptr)))
            return;
        // Only use the installed desktop speech voices. Do not pass user
        // supplied token IDs or file names through to SAPI.
        QString chinese;
        for (int i = 0; i < 1024; ++i) {
            auto token = std::make_shared<Com<ISpObjectToken>>();
            if (tokens->Next(1, &token->ptr, nullptr) != S_OK)
                break;
            Com<ISpDataKey> attrs;
            if (FAILED((*token)->OpenKey(L"Attributes", &attrs.ptr)))
                continue;
            auto vendor = attribute(attrs.ptr, L"Vendor");
            if (!vendor.startsWith("Microsoft", Qt::CaseInsensitive))
                continue;
            auto name = attribute(token->ptr, nullptr);
            if (name.isEmpty())
                name = attribute(attrs.ptr, L"Name");
            if (name.isEmpty())
                continue;
            names[name] = token;
            auto lang = attribute(attrs.ptr, L"Language").section(';', 0, 0).toUInt(nullptr, 16);
            if (chinese.isEmpty() && PRIMARYLANGID(lang) == LANG_CHINESE)
                chinese = name;
        }
        if (names.isEmpty())
            return;
        if (!voice.create(CLSID_SpVoice, IID_ISpVoice) ||
            !select(chinese.isEmpty() ? names.firstKey() : chinese))
            names.clear();
    }
    ~WindowsSpeech() override {
        if (voice.ptr)
            control(0);
    }
    QStringList voices() const override { return names.keys(); }
    bool select(const QString &name) override {
        auto token = names.value(name);
        if (!token || !voice.ptr || FAILED(voice->SetVoice(token->ptr)))
            return false;
        selected = token;
        return true;
    }
    bool option(int kind, int value) override {
        if (!voice.ptr || FAILED(kind ? voice->SetRate(value) : voice->SetVolume(USHORT(value))))
            return false;
        return Engine::option(kind, value);
    }
    bool say(const QString &text) override {
        if (!voice.ptr || !selected)
            return false;
        paused = false;
        return SUCCEEDED(voice->Speak(text.toStdWString().c_str(),
                                      SPF_IS_NOT_XML | SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr));
    }
    State state() const override {
        if (paused)
            return State::Paused;
        auto result = voice->WaitUntilDone(0);
        return result == S_FALSE ? State::Speaking : SUCCEEDED(result) ? State::Idle : State::Error;
    }
    bool control(int op) override {
        if (!voice.ptr)
            return false;
        if (op == 0) {
            if (paused)
                voice->Resume();
            paused = false;
            return SUCCEEDED(voice->Speak(nullptr, SPF_PURGEBEFORESPEAK | SPF_ASYNC, nullptr));
        }
        if (FAILED(op == 1 ? voice->Pause() : voice->Resume()))
            return false;
        paused = op == 1;
        return true;
    }
    Mono render(const QString &text) override {
        Com<IStream> bytes;
        Com<ISpStream> stream;
        Com<ISpVoice> renderer;
        const int frequency = 22050;
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, frequency, frequency * 2, 2, 16, 0};
        // MinGW's import library can omit the SPDFID_WaveFormatEx variable.
        constexpr GUID wave{0xc31adbae, 0x527f, 0x4ff5, {0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c}};
        if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &bytes.ptr)) ||
            !stream.create(CLSID_SpStream, IID_ISpStream) ||
            FAILED(stream->SetBaseStream(bytes.ptr, wave, &format)) ||
            !renderer.create(CLSID_SpVoice, IID_ISpVoice) || !configure(renderer.ptr) ||
            FAILED(renderer->SetOutput(stream.ptr, FALSE)) ||
            FAILED(renderer->Speak(text.toStdWString().c_str(), SPF_IS_NOT_XML, nullptr)))
            return {};
        STATSTG stat{};
        LARGE_INTEGER zero{};
        if (FAILED(bytes->Stat(&stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart > maxSamples ||
            FAILED(bytes->Seek(zero, STREAM_SEEK_SET, nullptr)))
            return {};
        QByteArray pcm(int(stat.cbSize.QuadPart), Qt::Uninitialized);
        ULONG read = 0;
        if (FAILED(bytes->Read(pcm.data(), ULONG(pcm.size()), &read)) || read != ULONG(pcm.size()))
            return {};
        return {frequency, pcm};
    }
};
} // namespace
std::unique_ptr<Engine> localEngine() {
    return std::make_unique<WindowsSpeech>();
}
} // namespace e::rt::speech
