// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// "Répéter la piste" with Memory Play's shared copy: a cue sheet track and an ordinary file played 25 times in a row
// without a hang, a gap or a second copy in RAM (and nothing left in RAM afterwards), and 200 tracks of 0,05 s chained
// gaplessly: very short tracks used to queue more starts than the engine keeps plans for, and the DAC never started.
#include "TestFramework.h"
#include "TestAudioFiles.h"
#include "../Source/Engine/PlaybackEngine.h"
#include "../Source/Output/CaptureBackend.h"
#include "../Source/Audio/MemoryPlayStream.h"

namespace
{
    using R = nx::PlaybackEngine::Repeat;

    nx::PlayableItem itemFor (const juce::String& uri)
    {
        nx::PlayableItem i;
        i.id = i.uri = uri;
        i.title = juce::File (uri.upToFirstOccurrenceOf ("#", false, false)).getFileNameWithoutExtension();
        return i;
    }

    struct Played { std::vector<int32_t> out; int changes = 0; int opens = 0; juce::uint64 underruns = 0; double seconds = 0.0; };

    /** Plays the queue on a virtual DAC (bit-perfect), turns the repeat off after `repeats` track starts. The virtual DAC
        runs faster than real time: each block waits for 64 ko ahead (more than the 150 ms the start waits for, less than
        the 16 short tracks the decoder may queue) or the decoder's end, so that it never runs dry in a test. */
    Played play (std::vector<nx::PlayableItem> items, R repeat, int repeats)
    {
        Played r;
        auto c = std::make_unique<nx::CaptureBackend>();
        auto* cap = c.get();
        nx::PlaybackEngine engine (std::move (c));
        auto st = engine.getSettings();
        st.transitionFades = false;
        st.memoryPlay = true;
        engine.setSettings (st);
        engine.onTrackChanged = [&] { ++r.changes; };
        engine.setRepeat (repeat);
        engine.setQueue (std::move (items), 0, true);
        // the message thread busy elsewhere for 0,3 s before it opens the DAC: the decoder runs ahead meanwhile (this is
        // what evicted the first track's plan when nothing bounded the queued starts)
        juce::Thread::sleep (300);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        int blocks = 0;
        constexpr int block = 512;
        while (juce::Time::getMillisecondCounterHiRes() - t0 < 30000.0)
        {
            engine.serviceMessageThread();
            if (engine.getState() == nx::PlaybackEngine::State::Stopped && blocks > 0) break;
            if (! cap->isRunning()) { juce::Thread::sleep (1); continue; }
            for (int w = 0; w < 2000 && engine.isDecoderBusy() && engine.getBufferedBytes() < (1u << 16); ++w) juce::Thread::sleep (1);
            cap->pump (block);
            if (repeat != R::Off && r.changes >= repeats) engine.setRepeat (R::Off);
            ++blocks;
        }
        r.seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        r.out = cap->capturedInt;
        r.opens = cap->opens;
        r.underruns = engine.getStats().underruns.load();
        return r;
    }

    /** `ref` k times in a row from the start, then whatever follows. */
    bool repeated (const std::vector<int32_t>& got, const std::vector<int32_t>& ref, int k)
    {
        if (got.size() < ref.size() * (size_t) k) return false;
        for (int i = 0; i < k; ++i)
            if (! std::equal (ref.begin(), ref.end(), got.begin() + (std::ptrdiff_t) (ref.size() * (size_t) i))) return false;
        return true;
    }

    /** Memory Play's copies are freed once the engine is gone (the loader thread may still be finishing). */
    bool ramReleased()
    {
        for (int i = 0; i < 2000 && nx::MemoryPlayStream::residentBytes() != 0; ++i) juce::Thread::sleep (1);
        return nx::MemoryPlayStream::residentBytes() == 0;
    }
}

NX_TEST_SECTION (146, "Répéter la piste avec Memory Play partagé (CUE et fichier), 200 pistes de 0,05 s, boucle A-B de 51 ms")
{
    const auto dir = t.tempDir.getChildFile ("repeat146");
    dir.createDirectory();

    // 1. a cue sheet track (0,4 s, the middle of a 3-track image) repeated 25 times
    {
        const int len = 17640;                                    // 0,4 s at 44,1 kHz
        const auto image = nxtest::randomPcm (len * 3, 2, 16, 146);
        nxtest::writeWav (dir.getChildFile ("image.wav"), &image, nullptr, 2, 44100, 16, 16, false);
        dir.getChildFile ("image.cue").replaceWithText ("FILE \"image.wav\" WAVE\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n"
                                                         "  TRACK 02 AUDIO\n    INDEX 01 00:00:30\n  TRACK 03 AUDIO\n    INDEX 01 00:00:60\n");
        const std::vector<int32_t> want (image.begin() + (std::ptrdiff_t) len * 2, image.begin() + (std::ptrdiff_t) len * 4);   // left-justified already
        const int loadsBefore = nx::MemoryPlayStream::completedLoads();
        const auto r = play ({ itemFor (dir.getChildFile ("image.cue").getFullPathName() + "#track=2") }, R::One, 25);
        const int loads = nx::MemoryPlayStream::completedLoads() - loadsBefore;
        t.check (r.seconds < 25.0 && repeated (r.out, want, 25) && r.underruns == 0 && r.opens == 1,
                 "piste CUE répétée 25 fois sans blocage ni coupure, bit à bit ("_t + juce::String (r.seconds, 2) + " s, "
                     + juce::String (r.changes) + " départs)");
        t.check (loads == 1 && ramReleased(), "une seule copie en RAM pour les 25 boucles ("_t + juce::String (loads) + "), libérée après l'arrêt");
    }

    // 2. an ordinary file of 0,125 s (the length that hung the DAC's start) repeated 25 times
    {
        const auto pcm = nxtest::randomPcm (6000, 2, 16, 1461);
        auto f = dir.getChildFile ("short.wav");
        nxtest::writeWav (f, &pcm, nullptr, 2, 48000, 16, 16, false);
        const auto& want = pcm;
        const int loadsBefore = nx::MemoryPlayStream::completedLoads();
        const auto r = play ({ itemFor (f.getFullPathName()) }, R::One, 25);
        const int loads = nx::MemoryPlayStream::completedLoads() - loadsBefore;
        t.check (r.seconds < 25.0 && repeated (r.out, want, 25) && r.underruns == 0 && loads == 1 && ramReleased(),
                 "fichier de 0,125 s répété 25 fois : sans blocage, bit à bit, une seule copie en RAM, libérée ("_t
                     + juce::String (r.seconds, 2) + " s)");
    }

    // 4. an A-B loop of 51 ms (50 ms is the shortest allowed) (a mark at each turn) while the message thread is busy: the marks stay bounded, the
    //    clock stays inside the loop, and the track still ends once the loop is cleared
    {
        const auto pcm = nxtest::randomPcm (48000, 2, 16, 1464);
        auto f = dir.getChildFile ("loop.wav");
        nxtest::writeWav (f, &pcm, nullptr, 2, 48000, 16, 16, false);
        auto c = std::make_unique<nx::CaptureBackend>();
        auto* cap = c.get();
        nx::PlaybackEngine engine (std::move (c));
        auto st = engine.getSettings();
        st.transitionFades = false;
        engine.setSettings (st);
        engine.setQueue ({ itemFor (f.getFullPathName()) }, 0, true);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        int blocks = 0;
        double maxPos = 0.0, minPos = 1e9;
        bool looped = false, cleared = false, stopped = false;
        while (juce::Time::getMillisecondCounterHiRes() - t0 < 20000.0)
        {
            engine.serviceMessageThread();
            if (engine.getState() == nx::PlaybackEngine::State::Stopped && blocks > 0) { stopped = true; break; }
            if (! cap->isRunning()) { juce::Thread::sleep (1); continue; }
            for (int w = 0; w < 2000 && engine.isDecoderBusy() && engine.getBufferedBytes() < (1u << 15); ++w) juce::Thread::sleep (1);
            cap->pump (256);
            ++blocks;
            if (blocks == 20) { engine.setLoop (0.40, 0.451); juce::Thread::sleep (400); }   // the decoder alone for 0,4 s
            if (blocks > 200 && blocks < 1200) { looped = looped || engine.isLoopActive(); const double p = engine.getPositionSeconds(); maxPos = juce::jmax (maxPos, p); minPos = juce::jmin (minPos, p); }
            if (blocks == 1200) { engine.clearLoop(); cleared = true; }
        }
        t.check (looped && cleared && stopped && maxPos < 0.47 && minPos > 0.38,
                 "boucle A-B de 51 ms : horloge dans la boucle ("_t + juce::String (minPos, 3) + " … " + juce::String (maxPos, 3)
                     + " s), fin normale une fois la boucle retirée");
    }

    // 3. 200 tracks of 0,05 s in a row: gapless, the DAC opened once, nothing lost
    {
        std::vector<nx::PlayableItem> items;
        std::vector<int32_t> want;
        for (int i = 0; i < 200; ++i)
        {
            const auto pcm = nxtest::randomPcm (2400, 2, 16, 2000u + (uint32_t) i);
            auto f = dir.getChildFile ("tiny" + juce::String (i) + ".wav");
            nxtest::writeWav (f, &pcm, nullptr, 2, 48000, 16, 16, false);
            items.push_back (itemFor (f.getFullPathName()));
            want.insert (want.end(), pcm.begin(), pcm.end());
        }
        const auto r = play (std::move (items), R::Off, 0);
        t.check (r.seconds < 25.0 && repeated (r.out, want, 1) && r.underruns == 0 && r.opens == 1 && r.changes >= 200,
                 "200 pistes de 0,05 s enchaînées sans coupure, DAC ouvert une fois ("_t + juce::String (r.seconds, 2) + " s, "
                     + juce::String (r.changes) + " changements)");
    }
}
