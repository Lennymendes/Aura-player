// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Enhanced LRC (A2): <mm:ss.xx> / <mm:ss.xxx> word timings, refrains with several time tags, [offset:], the karaoke
// progress inside a word, and plain LRC / embedded lyrics read exactly as before.
#include "TestFramework.h"
#include "../Source/Library/Lyrics.h"

NX_TEST_SECTION (147, "Paroles Enhanced LRC : mots horodatés, refrains, [offset:], progression dans le mot")
{
    // 1. word timings, milliseconds too, an end tag after the last word
    {
        const auto l = nx::parseLrc ("[00:10.00]<00:10.00>Night <00:10.500>drive <00:11.20>tonight<00:12.00>\n[00:15.00]Next line\n");
        const auto& w = l.lines[0].words;
        const bool ok = l.synced && l.lines.size() == 2 && l.lines[0].text == "Night drive tonight" && w.size() == 4
                        && w[0].time == 10.0 && w[0].start == 0 && w[0].length == 6
                        && std::abs (w[1].time - 10.5) < 1e-9 && w[1].start == 6 && w[1].length == 6
                        && std::abs (w[2].time - 11.2) < 1e-9 && w[2].start == 12 && w[2].length == 7
                        && w[3].time == 12.0 && w[3].length == 0 && l.lines[1].words.empty();
        t.check (ok, "Enhanced LRC : <mm:ss.xx> et <mm:ss.xxx>, position de chaque mot dans la ligne, balise de fin"_t);

        // inside a word: from its start to the next word's start, characters filled in proportion
        const bool progress = std::abs (l.sungCharacters (0, 9.0) - 0.0) < 1e-9          // before the first word
                              && std::abs (l.sungCharacters (0, 10.25) - 3.0) < 1e-9     // half of "Night "
                              && std::abs (l.sungCharacters (0, 10.85) - 9.0) < 1e-9     // half of "drive "
                              && std::abs (l.sungCharacters (0, 11.60) - 15.5) < 1e-9    // half of "tonight" (end tag at 12 s)
                              && std::abs (l.sungCharacters (0, 13.0) - 19.0) < 1e-9     // all sung
                              && l.sungCharacters (1, 15.5) < 0.0;                         // a plain line: no word timing
        t.check (progress, "progression mot à mot : remplissage proportionnel dans le mot en cours, ligne simple inchangée"_t);
    }

    // 2. a refrain with two time tags: the word timings follow each occurrence; [offset:] moves lines and words
    {
        const auto l = nx::parseLrc ("[offset:+250]\n[00:20.00][01:20.00]<00:20.00>La <00:20.40>la <00:20.80>la\n");
        const bool ok = l.lines.size() == 2 && std::abs (l.lines[0].time - 19.75) < 1e-9 && std::abs (l.lines[1].time - 79.75) < 1e-9
                        && std::abs (l.lines[0].words[1].time - 20.15) < 1e-9 && std::abs (l.lines[1].words[1].time - 80.15) < 1e-9
                        && std::abs (l.lines[1].words[2].time - 80.55) < 1e-9;
        t.check (ok, "refrain à deux horodatages : les mots suivent chaque reprise, [offset:+250] appliqué aux lignes et aux mots"_t);
    }

    // 3. text before the first word tag starts with the line; a voice prefix and leading spaces are dropped from the text
    {
        const auto l = nx::parseLrc ("[00:05.00]v2:   Oh <00:05.60>yeah\n");
        const auto& w = l.lines[0].words;
        t.check (l.lines[0].text == "Oh yeah" && w.size() == 2 && w[0].time == 5.0 && w[0].start == 0 && w[0].length == 3
                     && w[1].start == 3 && w[1].length == 4,
                 "texte avant la première balise rattaché au début de la ligne, préfixe de voix et espaces retirés"_t);
    }

    // 4. plain LRC and unsynced text exactly as before (the karaoke is only an extra)
    {
        const auto plain = nx::parseLrc ("[ar:Zeyn]\n[00:01.00]Un\n[00:02.00]Deux\n");
        const auto text = nx::parseLrc (juce::String::fromUTF8 ("Première ligne\nDeuxième ligne\n"));
        const auto round = nx::parseLrc (nx::toLrc (plain));
        t.check (plain.synced && plain.lines.size() == 2 && plain.lines[0].words.empty() && ! text.synced
                     && text.plain == juce::String::fromUTF8 ("Première ligne\nDeuxième ligne") && round.lines.size() == 2
                     && plain.indexAt (1.5) == 0,
                 "LRC simple, texte non synchronisé et aller-retour toLrc inchangés"_t);
    }

    // 5. the listener's offset: + = lyrics earlier (what the views add to the playback position)
    {
        auto l = nx::parseLrc ("[00:10.00]A\n[00:20.00]B\n");
        l.offset = 0.5;
        t.check (l.indexAt (19.6 + l.offset) == 1 && l.indexAt (19.4 + l.offset) == 0,
                 "décalage de l'auditeur : +500 ms, la ligne suivante arrive 0,5 s plus tôt"_t);
    }
}
