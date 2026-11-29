// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// The operating system's own volume control of an output device (the UAC2 feature unit of a USB DAC):
//   macOS    CoreAudio  VirtualMainVolume, else the main volume control, else the two channel controls
//   Windows  WASAPI     IAudioEndpointVolume (master scalar of the endpoint)
//   Linux    ALSA       the mixer of the card that carries the device (Master / PCM / Headphone / Speaker)
// Every function here is called from the controller's worker thread (and once from the message thread when a device
// is attached). Nothing runs on the audio thread. A device without such a control gives no backend.
#include "HardwareVolume.h"

#if JUCE_MAC
 #include "JuceDeviceBackend.h"
 #include <CoreAudio/CoreAudio.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <endpointvolume.h>
 #include <functiondiscoverykeys_devpkey.h>
#elif JUCE_LINUX && JUCE_ALSA
 #include <alsa/asoundlib.h>
#endif

#include <algorithm>
#include <cmath>

namespace nx
{

#if JUCE_MAC
namespace
{
    constexpr AudioObjectPropertySelector kVirtualMainVolume = 0x766D7663;     // 'vmvc': kAudioHardwareServiceDeviceProperty_VirtualMainVolume
    constexpr AudioObjectPropertyElement kMainElement = 0;

    class CoreAudioVolume final : public HardwareVolumeBackend
    {
    public:
        CoreAudioVolume (AudioObjectID d, std::vector<AudioObjectPropertyAddress> c) : dev (d), controls (std::move (c)) {}

        juce::String getName() const override { return "UAC2 · CoreAudio"; }

        bool read (double& level) override
        {
            double sum = 0.0;
            for (auto& a : controls)
            {
                Float32 v = 0;
                UInt32 size = sizeof (v);
                if (AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &v) != noErr) return false;
                sum += v;
            }
            level = std::clamp (sum / (double) controls.size(), 0.0, 1.0);
            return true;
        }

        bool write (double level) override
        {
            bool ok = true;
            const Float32 v = (Float32) std::clamp (level, 0.0, 1.0);
            for (auto& a : controls) ok = AudioObjectSetPropertyData (dev, &a, 0, nullptr, sizeof (v), &v) == noErr && ok;
            return ok;
        }

    private:
        AudioObjectID dev;
        std::vector<AudioObjectPropertyAddress> controls;
    };

    bool usable (AudioObjectID dev, const AudioObjectPropertyAddress& a)
    {
        Boolean settable = false;
        Float32 v = 0;
        UInt32 size = sizeof (v);
        return AudioObjectHasProperty (dev, &a)
            && AudioObjectIsPropertySettable (dev, &a, &settable) == noErr && settable
            && AudioObjectGetPropertyData (dev, &a, 0, nullptr, &size, &v) == noErr;
    }
}

std::unique_ptr<HardwareVolumeBackend> createOsHardwareVolume (const juce::String& deviceName)
{
    const auto dev = (AudioObjectID) coreaudio::findDeviceId (deviceName);
    if (dev == kAudioObjectUnknown) return nullptr;
    const auto out = kAudioDevicePropertyScopeOutput;
    const AudioObjectPropertyAddress virtualMain { kVirtualMainVolume, out, kMainElement };
    const AudioObjectPropertyAddress main { kAudioDevicePropertyVolumeScalar, out, kMainElement };
    const AudioObjectPropertyAddress left { kAudioDevicePropertyVolumeScalar, out, 1 }, right { kAudioDevicePropertyVolumeScalar, out, 2 };
    if (usable (dev, virtualMain)) return std::make_unique<CoreAudioVolume> (dev, std::vector<AudioObjectPropertyAddress> { virtualMain });
    if (usable (dev, main))        return std::make_unique<CoreAudioVolume> (dev, std::vector<AudioObjectPropertyAddress> { main });
    if (usable (dev, left) && usable (dev, right))
        return std::make_unique<CoreAudioVolume> (dev, std::vector<AudioObjectPropertyAddress> { left, right });
    return nullptr;
}

#elif JUCE_WINDOWS
namespace
{
    struct ComScope        // every thread that touches the endpoint joins COM first
    {
        HRESULT hr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        ~ComScope() { if (SUCCEEDED (hr)) CoUninitialize(); }
    };
    void ensureCom() { thread_local ComScope scope; juce::ignoreUnused (scope); }

    class WasapiVolume final : public HardwareVolumeBackend
    {
    public:
        explicit WasapiVolume (IAudioEndpointVolume* v) : volume (v) {}
        ~WasapiVolume() override { ensureCom(); if (volume != nullptr) volume->Release(); }

        juce::String getName() const override { return "UAC2 · WASAPI"; }

        bool read (double& level) override
        {
            ensureCom();
            float v = 0.0f;
            if (FAILED (volume->GetMasterVolumeLevelScalar (&v))) return false;
            level = std::clamp ((double) v, 0.0, 1.0);
            return true;
        }

        bool write (double level) override
        {
            ensureCom();
            return SUCCEEDED (volume->SetMasterVolumeLevelScalar ((float) std::clamp (level, 0.0, 1.0), nullptr));
        }

    private:
        IAudioEndpointVolume* volume;
    };
}

std::unique_ptr<HardwareVolumeBackend> createOsHardwareVolume (const juce::String& deviceName)
{
    ensureCom();
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &en)))
        return nullptr;
    IMMDeviceCollection* col = nullptr;
    IAudioEndpointVolume* found = nullptr;
    if (SUCCEEDED (en->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &col)))
    {
        UINT count = 0;
        col->GetCount (&count);
        for (UINT i = 0; i < count && found == nullptr; ++i)
        {
            IMMDevice* dev = nullptr;
            if (FAILED (col->Item (i, &dev))) continue;
            IPropertyStore* props = nullptr;
            if (SUCCEEDED (dev->OpenPropertyStore (STGM_READ, &props)))
            {
                PROPVARIANT v;
                PropVariantInit (&v);
                if (SUCCEEDED (props->GetValue (PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR)
                {
                    const auto name = juce::String (juce::CharPointer_UTF16 ((const juce::CharPointer_UTF16::CharType*) v.pwszVal));
                    // the engine's device name is the endpoint's friendly name; an ASIO driver's name is a part of it
                    if (name == deviceName || (deviceName.isNotEmpty() && (name.containsIgnoreCase (deviceName) || deviceName.containsIgnoreCase (name))))
                        dev->Activate (__uuidof (IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**) &found);
                }
                PropVariantClear (&v);
                props->Release();
            }
            dev->Release();
        }
        col->Release();
    }
    en->Release();
    return found != nullptr ? std::make_unique<WasapiVolume> (found) : nullptr;
}

#elif JUCE_LINUX && JUCE_ALSA
namespace
{
    class AlsaVolume final : public HardwareVolumeBackend
    {
    public:
        AlsaVolume (snd_mixer_t* m, snd_mixer_elem_t* e) : mixer (m), elem (e)
        {
            snd_mixer_selem_get_playback_volume_range (elem, &lo, &hi);
        }
        ~AlsaVolume() override { snd_mixer_close (mixer); }

        juce::String getName() const override { return "UAC2 · ALSA"; }

        bool read (double& level) override
        {
            snd_mixer_handle_events (mixer);                          // takes the changes made elsewhere into account
            long v = 0;
            if (snd_mixer_selem_get_playback_volume (elem, SND_MIXER_SCHN_FRONT_LEFT, &v) < 0 || hi <= lo) return false;
            level = std::clamp ((double) (v - lo) / (double) (hi - lo), 0.0, 1.0);
            return true;
        }

        bool write (double level) override
        {
            return snd_mixer_selem_set_playback_volume_all (elem, lo + std::lround (std::clamp (level, 0.0, 1.0) * (double) (hi - lo))) >= 0;
        }

    private:
        snd_mixer_t* mixer;
        snd_mixer_elem_t* elem;
        long lo = 0, hi = 0;
    };
}

std::unique_ptr<HardwareVolumeBackend> createOsHardwareVolume (const juce::String& deviceName)
{
    if (deviceName.isEmpty()) return nullptr;
    for (int card = -1; snd_card_next (&card) >= 0 && card >= 0;)
    {
        char* cardName = nullptr;
        if (snd_card_get_name (card, &cardName) < 0 || cardName == nullptr) continue;
        const bool mine = deviceName.containsIgnoreCase (juce::String::fromUTF8 (cardName));
        free (cardName);
        if (! mine) continue;

        snd_mixer_t* mixer = nullptr;
        const auto hw = ("hw:" + juce::String (card)).toStdString();
        if (snd_mixer_open (&mixer, 0) < 0) return nullptr;
        if (snd_mixer_attach (mixer, hw.c_str()) < 0 || snd_mixer_selem_register (mixer, nullptr, nullptr) < 0 || snd_mixer_load (mixer) < 0)
        {
            snd_mixer_close (mixer);
            return nullptr;
        }
        snd_mixer_elem_t* best = nullptr;
        int bestRank = 99;
        static const char* const preferred[] = { "Master", "PCM", "Headphone", "Speaker", "Digital" };
        for (auto* e = snd_mixer_first_elem (mixer); e != nullptr; e = snd_mixer_elem_next (e))
        {
            if (! snd_mixer_selem_is_active (e) || ! snd_mixer_selem_has_playback_volume (e)) continue;
            int rank = 50;
            for (int i = 0; i < 5; ++i) if (juce::String (snd_mixer_selem_get_name (e)).equalsIgnoreCase (preferred[i])) rank = i;
            if (rank < bestRank) { best = e; bestRank = rank; }
        }
        if (best == nullptr) { snd_mixer_close (mixer); return nullptr; }
        return std::make_unique<AlsaVolume> (mixer, best);
    }
    return nullptr;
}

#else
std::unique_ptr<HardwareVolumeBackend> createOsHardwareVolume (const juce::String&) { return nullptr; }
#endif

} // namespace nx
