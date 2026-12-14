# Aura 1.0 — lecteur bit-perfect PCM · DXD · DSD

Lecteur audiophile de **NextDSP** (AuraEngine DSD, AuraDAW). C++20 · JUCE 8.0.15 · macOS (CoreAudio) ·
Windows (ASIO, WASAPI exclusif) · Linux (ALSA). Logiciel **propriétaire** (voir « Licences »).

- **Moteur bit-perfect** : les échantillons entiers ne passent jamais par le flottant ; DSD natif (ASIO),
  DoP partout, conversion DSD → DXD 64 bits si le DAC ne prend que le PCM ; gapless ; changement automatique de
  fréquence du DAC ; Signal Path détaillé.
- **Bibliothèque locale et réseau** (SQLite, recherche plein texte) : fichiers locaux et partages montés
  surveillés, serveurs UPnP / DLNA du NAS (découverte automatique ou adresse IP, navigation par dossiers et pochettes).
  Les connecteurs de streaming (Qobuz, Tidal, Spotify, YouTube Music) restent dans le code mais sont retirés de
  l'interface pour l'instant (`-DNX_ENABLE_STREAMING=ON` pour les rétablir).
- **Interface NX** : verre dépoli sur la pochette floutée, barre latérale en trois piliers (Local,
  Favoris, Playlists) étendue ou compacte, filtres par qualité en pastilles (DXD, DSD, Hi-Res, CD), pages artistes
  (photo, bannière, biographie), réglages en fenêtre modale à 6 onglets (Profil & Apparence, Audio & Sortie DAC, Lecture & Volume, Immersive & Paroles, Bibliothèque & Réseau, Intégrations & Licence) avec tableau de bord matériel, vue immersive plein écran,
  assistant de premier démarrage (dont une étape profil : nom d'affichage, 8 avatars dessinés ou photo importée, gardés sur l'ordinateur), interface en français ou en anglais.
- **AURA DSP** (64 bits, préampli commun sans écrêtage) : égaliseur casque avec la base **OPRA** embarquée (profils
  paramétriques hors ligne), égaliseur paramétrique 7 à 20 bandes, **convolution FIR 64 bits** (correction de pièce :
  .wav REW / Acourate / rePhase, paquets .zip multi-fréquences, .cfg True Stereo ; FFT `pffft` en double), Stage Air,
  E9DS, Smart Ear Comfort, Auto-Headroom True Peak. Tout coupé : sortie bit-perfect.
- **Feuilles CUE** : `.cue` externes (image WAV, FLAC, AIFF, WavPack, ou plusieurs fichiers) et embarquées (texte
  CUESHEET des tags, bloc natif FLAC), UTF-8 / Windows-1252 ; l'image n'apparaît pas en double ; pistes gapless sans
  rouvrir le DAC, une seule copie Memory Play pour toute l'image.
- **Paroles Enhanced LRC** : mots horodatés <mm:ss.xx> mis en valeur au fil du chant (Now Playing et Vue Immersive),
  refrains à plusieurs horodatages, [offset:], décalage rapide par morceau (±100 / ±500 ms) gardé dans la bibliothèque.
- **Paroles en ligne (LRCLIB)** : seulement sans paroles locales, sur bouton (ou automatiquement si activé dans Réglages
  › Paroles), correspondance exacte par la durée puis recherche filtrée, cache dans la bibliothèque (absences revérifiées
  après 7 jours), « Enregistrer en .lrc » sur action manuelle ; fichiers audio jamais modifiés.
- **Linux : MPRIS2 et anti-veille** : touches multimédia et « En cours » du bureau (org.mpris.MediaPlayer2.aura, pochette
  en file://), veille empêchée pendant la lecture (portail Inhibit, sinon ScreenSaver) ; libdbus-1 chargée à l'exécution,
  rien sans bus de session.
- **ReplayGain** : Album / Piste / Auto, tags ReplayGain 1 / 2 et R128 (Opus), sinon mesure BS.1770-4 d'Aura (filtre K
  calculé pour la fréquence réelle, 44,1 à 384 kHz) gardée dans la bibliothèque, fichiers jamais modifiés ; un seul étage
  de gain avec l'Auto-Headroom, anti-écrêtage ; désactivé : bit-perfect strict.
- **SACD / DSD** : images .iso (zones 2 et 6 canaux, SACD Text), DSF, DFF, y compris **DST** (DFF / SACD compressés).
- **Matériel** : profils dédiés Merging Anubis et RME ADI-2 (sélecteur dans la barre de lecture), Memory Play
  (morceau entier en RAM), veille empêchée pendant la lecture, Outils Studio (mono, Mid / Side, phase, crossfeed),
  pont vers AuraEngine X.
- **Aura Remote** : QR code à scanner, le téléphone pilote la lecture, le volume, la boucle A-B et les profils
  depuis son navigateur (serveur local démarré à la demande).
- **Extensible** : page « Extensions » (galerie à la Spicetify, aperçus en direct, activation en un clic),
  catalogue de plug-ins en plus, thèmes `.nxtheme` rechargés à chaud (CSS + shader GLSL, disposition de la vue
  immersive), plug-ins d'interface en JavaScript, plug-ins DSP en C.

Captures (rendues par le banc d'essai) : `docs/screenshots/`.


## Éditions Free et Premium (v1.0.0, nextdsp.com)

| Aura Free | Aura Premium (en plus) |
|---|---|
| PCM jusqu'à 24 bits / 192 kHz : FLAC, ALAC, WAV, AIFF, WavPack PCM, Opus, MP3, Ogg | DSD natif / DoP (DSF, DFF, DST, WavPack DSD), images SACD .iso, DXD 352,8 / 384 kHz |
| CUE, M3U / PLS, bibliothèque locale (partages SMB / NFS montés compris) | NAS UPnP / DLNA et Jellyfin, Google Drive, Aura Remote |
| Paroles (Enhanced LRC, LRCLIB), Discord Rich Presence, Vue Immersive (Classique, Minimaliste, Sonoma) | Studio View, styles immersifs Solarium et Spectrum Deck, éditeur de métadonnées |
| AURA DSP : OPRA, profils Aura, EQ paramétrique, Smart Crossfeed, ReplayGain, Auto-Headroom, préréglage Bit-Perfect | Convolution FIR 64 bits, E9DS et Smart Ear Comfort, Stage Air, préréglages nommés et profils par DAC, modulateur PCM → DSD, suréchantillonnage DXD |
| Mode partagé | Mode exclusif (Hog Mode / WASAPI exclusif / ASIO), profils matériels (Anubis, ADI-2, KA17) |

Une clé retirée ne fait rien perdre : les étages Premium sont contournés, leurs réglages restent enregistrés et
reviennent tels quels avec la clé. Boutique : `https://nextdsp.com` (`purchaseUrl` dans settings.json pour une autre
adresse) ; canal de mises à jour : option CMake `NX_UPDATE_URL`, ou `updateUrl` dans settings.json.

## Compiler

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release          # JUCE 8.0.15 téléchargé automatiquement
cmake --build build --config Release
```

| Système | Particularités |
|---|---|
| macOS 11+ | rien à installer ; l'app n'est pas signée : clic droit › Ouvrir au premier lancement |
| Windows | Visual Studio 2022. **ASIO** (PCM + DSD natif) : `-DNX_ASIO_SDK_DIR=C:/SDK/asiosdk` (SDK Steinberg, non fourni). Sans lui : WASAPI exclusif |
| Linux | `libasound2-dev libcurl4-openssl-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libgl1-mesa-dev libsqlite3-dev` |

Options CMake : `NX_JUCE_DIR` (JUCE local), `NX_ENABLE_OPENGL` (shaders de thèmes, ON), `NX_LTO` (OFF ; le linker Xcode récent plante avec LTO),
`NX_ENABLE_STREAMING` (OFF : sources Qobuz / Tidal / Spotify / YouTube dans l'interface),
`NX_BUNDLED_SQLITE` (toujours actif sous Windows), `NX_GDRIVE_CLIENT_ID` / `NX_GDRIVE_CLIENT_SECRET` (facultatifs,
pour vos propres essais Google Drive ; la version publiée n'embarque aucun identifiant Google).

La CI (`.github/workflows/build.yml`) compile macOS, Windows (avec ASIO) et Linux, lance le banc d'essai et publie
les archives sur une étiquette `v*`.

## Banc d'essai

```bash
"build/NXPlayer_artefacts/Release/Aura" --selftest [filtre]        # Linux / Windows
"build/NXPlayer_artefacts/Release/Aura.app/Contents/MacOS/Aura" --selftest
```

87 sections (un numéro chacune, titres ci-dessous tels qu'affichés par le banc), code de sortie 0 si tout
passe ; le total des vérifications s'affiche à la fin. Elles écrivent les fichiers de test et les captures d'écran
dans le dossier temporaire `NXPlayer_selftest`.

| # | Section |
|---|---|
| 101 | Ring SPSC et encodeur exact (2^24 valeurs) |
| 102 | Décodeurs PCM : WAV, RF64, AIFF, AIFF-C (bit à bit) |
| 103 | Décodeurs sans perte : FLAC et ALAC (bit à bit) |
| 104 | Décodeurs DSD : DSF (LSB / MSB) et DFF |
| 105 | DSP 64 bits : DSD -> DXD et rééchantillonnage sinc |
| 106 | Moteur : bit-perfect, gapless, changement de format |
| 107 | Moteur : DoP, DSD natif, DSD -> PCM |
| 108 | Moteur : seek, volume, suréchantillonnage, Signal Path |
| 109 | Profils matériel : Merging Anubis / RAVENNA (DXD, phase minimale, DoP Sync Safe) |
| 110 | Boucle A-B sans coupure : le DAC n'est jamais rouvert, fondu de 4 ms en PCM |
| 111 | Moteur v1 : Memory Play (fichier en RAM) et Outils Studio (mono, M/S, phase, crossfeed) |
| 112 | Étape 6 : images SACD (.iso) : TOC, SACD Text, zones 2ch / 6ch, lecture DSD, DST |
| 113 | Ordre de lecture : répétition (piste / file) et lecture aléatoire sans répétition |
| 114 | Partie 2/3 : décodeur DST (MPEG-4), SACD / DFF compressés, 6 canaux sur une sortie stéréo |
| 115 | Édition Free dans le moteur : PCM jusqu'à 192 kHz, Studio Master refusés |
| 116 | Sous-étape A : DAC qui ne cadence plus (reprise complète, sortie partagée, message clair) |
| 117 | Sous-étape F : multicanal Auto / Stéréo / Multicanal, couche stéréo SACD, correspondance des sorties |
| 118 | Sous-étape G : modulateur PCM -> DSD (bruit dans la bande, stabilité à 0 dBFS, charge CPU) |
| 119 | Sous-étape H : DSD -> DXD 64 bits -> DSP -> modulateur DSD (sortie DSD conservée) |
| 120 | Transitions sans pop : micro-fondus de 10 ms, remise à zéro du DSP, fréquence fixe en Bluetooth |
| 121 | Étape 2 : E9DS (de-esser transparent) : bande seule, bit-identique sous le seuil, sans clic, 0 allocation |
| 122 | Étape 3 : XZ Automatic (taux DSD selon la source), repli sur le DAC, fondu de sortie avant changement de taux |
| 123 | E9DS avec la conversion PCM -> DSD (XZ Automatic, DSD128 fixe) : en DXD avant le modulateur |
| 124 | Auto-Headroom True Peak : mesure BS.1770-4, atténuation par piste, bit-perfect sous le plafond, 0 allocation |
| 125 | Smart Ear Comfort : profil de mastering (DR, aigus 6-10 kHz), E9DS dosé par piste, bit-perfect sur le reste, 0 allocation |
| 126 | Studio View & Tag & Cover Doctor : faux Hi-Res, spectre en direct, doublons classés, audit, sans perte de données |
| 127 | Studio View : spectre en direct haute résolution (jusqu'à Nyquist), 0 allocation côté thread audio |
| 128 | Profils casque : HD 650 et Momentum M2 alignés sur les courbes de référence de l'éditeur EQ (à 0,3 dB près) |
| 129 | Stage Air : Mid / Side sans perte, Side seul, neutre sous 200 Hz, marge, bypass et réglages sans clic |
| 130 | Minuterie de veille : fondu PCM (volume intact), arrêt DSD sans traitement, fin du morceau / de l'album |
| 131 | Intégrations : Discord Rich Presence (IPC local, activité Listening, pochettes) |
| 132 | Intégrations : jetons masqués (audio.log, résumé et zip de diagnostic) |
| 134 | OPRA : base de profils casque embarquée (chargement, validation, hors ligne) |
| 135 | OPRA : filtres 64 bits exacts de 44,1 à 384 kHz, préampli sans écrêtage, changement de profil sans clic |
| 136 | Convolution FIR 64 bits : exactitude, retards, filtres connus, matrice 2x2, reprise, temps réel |
| 137 | Convolution FIR : import .wav / .zip / .cfg, rééchantillonnage à 0 dB, limites, bibliothèque de filtres |
| 138 | Convolution FIR dans la chaîne : bit-perfect coupée, fondus sans clic en DXD, fréquences, reprise, préampli commun |
| 139 | Préréglages AURA DSP : chaîne entière basculée sans clic en 384 kHz et PCM → DSD, Bit-Perfect complet, filtre FIR supprimé, persistance |
| 140 | Préréglages AURA DSP : bibliothèque (enregistrer, modifié *, renommer, dupliquer, supprimer, import / export .json), ancien profil et redémarrage |
| 141 | Préréglages AURA DSP par sortie : liaison, changement de port USB (2- / (2)), identifiant système, option coupée, sortie non liée, DAC rebranché |
| 142 | WavPack (PCM, flottant, hybride .wvc, DSD) et Opus (pre-skip, gain, R128) : décodage, tags APEv2 / OpusTags |
| 143 | Feuilles CUE : UTF-8 / Windows-1252, INDEX 00 / 01, bibliothèque sans doublon, lecture gapless bit-perfect, recherche, CUE embarqués |
| 144 | Playlists M3U / M3U8 / PLS : import (relatif, absolu, Latin-1, UTF-8, introuvables), export aller-retour |
| 145 | ReplayGain : BS.1770-4 à toutes les fréquences, tags multi-formats, RG2 / R128, anti-écrêtage, Auto, SQLite, bit-perfect |
| 146 | Répéter la piste avec Memory Play partagé (CUE et fichier), 200 pistes de 0,05 s, boucle A-B de 51 ms |
| 147 | Paroles Enhanced LRC : mots horodatés, refrains, [offset:], progression dans le mot |
| 148 | Paroles en ligne LRCLIB : serveur local, repli recherche, 404 / hors ligne / délai, cache, aucune écriture audio |
| 149 | Linux : MPRIS2 (org.mpris.MediaPlayer2.aura), pochette, volume verrouillé, anti-veille, sans bus de session |
| 150 | Éditions Free / Premium v1.0.0 : étages Premium contournés sans perte, Bit-Perfect libre, invitations, clé de test |
| 151 | Réglages en 6 onglets : chaque réglage une fois et une seule, anciens onglets redirigés, LRCLIB pour un nouveau profil |
| 152 | Profil : nom, 8 avatars intégrés, photo importée (256 px), refus d'un faux fichier, étape de l'assistant, Réglages › Profil |
| 153 | Vue immersive : 5 styles (Solarium, Spectrum Deck en Premium), portrait, 6 arrière-plans, cartes d'aperçu |
| 154 | Pochettes animées : WebP image par image, GIF sous 64 Mo, mouvement lent, désactivées par défaut et en mode Streamer |
| 155 | Commandes sans fenêtre : boucle A-B en un bouton, muet et retour, 100 % bit-perfect, gain ReplayGain appliqué |
| 156 | Pont local Stream Deck : 127.0.0.1 seulement, jeton, streamdeck.json atomique (0600), SSE, 8 clients, commandes |
| 157 | Pont Stream Deck, instantané : badges PCM / DXD 384 kHz / DSD DoP, axe de conversion, sections, changement poussé aussitôt |
| 158 | Pont Stream Deck, commandes : premium_required sans fenêtre en Free, volume en dB accroché à 0 dB, refusé en DoP, conversion, DAC, minuterie, RG, favori |
| 159 | Vue immersive : le fond suit la pochette (arrivée différée, changement de piste, piste sans pochette, ouverture en cours de lecture) |
| 160 | Accueil : salutation avec le nom du profil (FR / EN, vide, changement) ; mouvement lent d'une pochette 16:9 sans bord vide |
| 161 | Pochettes animées : nom libre détecté (WebP avant GIF), cover / folder prioritaires, fixe ou abîmé refusé ; bouton de la Vue immersive, réglage et Stream Deck synchronisés, mode Streamer |
| 162 | RangeStream (Google Drive) : octets identiques en lecture et en sauts, cache sans requête, 200 / 206, 429, 401, coupure, éviction LRU sans toucher au fichier lu |
| 163 | Connexion Google (Drive) : PKCE S256, state, port libre, rafraîchissement, révocation, jetons masqués, accounts.json 0600 atomique, import du JSON Google |
| 164 | Google Drive, indexation : dossiers et pages, tags par requêtes Range, pochette avec jeton, .cue / .iso ignorés, Drive partagés, 429, changements, jeton de page expiré, déconnexion |
| 165 | Google Drive, lecture : FLAC 24/192 enchaîné sans blanc, DXD, DSF, saut ; octets identiques au même fichier lu sur le disque, Signal Path « Google Drive » |
| 166 | Google Drive, éditions : Premium (invitation en Free comme le NAS, aucune synchronisation), page ouverte avec une clé |
| 167 | Google Drive, incidents : erreur réseau en cours de piste, piste suivante, réseau bloqué, changement de piste immédiat, fermeture sans blocage |
| 201 | Tags : FLAC (Vorbis + PICTURE), ID3v2 (WAV, DSF), MP4 |
| 202 | Bibliothèque SQLite : import, albums, recherche plein texte, playlists |
| 203 | Veille de dossiers : ajout, suppression, sous-dossiers |
| 204 | Paroles synchronisées (LRC) |
| 205 | Connecteurs : signatures, manifestes, DASH -> FLAC, DIDL-Lite, fusion |
| 206 | NAS : flux HTTP progressif vers le moteur (bit-perfect) |
| 207 | OAuth : serveur de retour local (préconnexion, favicon, code) |
| 208 | NAS UPnP / DLNA de bout en bout : découverte, navigation paginée, import, lecture bit-perfect |
| 209 | Hors-ligne : téléchargement depuis le NAS / Jellyfin vers la bibliothèque locale |
| 210 | Bibliothèque v1 : filtres DXD / DSD / Hi-Res / CD, genres, favoris, playlists, nettoyage NAS |
| 211 | Pages artistes : photo, bannière et biographie (TheAudioDB, repli Wikipédia, cache) |
| 212 | Sous-étape C : pochettes du dossier (noms, sous-dossiers, CD1/CD2, à la lecture et pour Aura Remote) |
| 213 | Étape 3 : pochettes (dossier, formats rares), tri, édition d'album |
| 214 | Étape 6 : bibliothèque et analyse des images SACD (.iso) |
| 215 | Analyse de piste en arrière-plan : forme d'onde, Peak / RMS / DR, canaux (PCM et DSD) |
| 301 | Interface complète hors écran (captures de chaque page) |
| 401 | Thèmes .nxtheme : CSS, rechargement à chaud, import / export |
| 402 | Plug-ins d'interface JavaScript |
| 403 | Plug-in DSP en C (ABI nxplayer_dsp.h) dans la chaîne d'écoute |
| 404 | Édition Free / Premium : clés de licence Ed25519, mises à jour |
| 501 | Aura Remote (HTTP, jeton, QR code), pont AuraEngine X, système, dictionnaire anglais |

Le DAC du banc est virtuel (`CaptureBackend`) : il enregistre ce que le moteur envoie. Les pilotes réels
(CoreAudio, ASIO, WASAPI) ne sont pas testés par ce banc ; voir « Limites ».

## Architecture

| Dossier | Contenu |
|---|---|
| `Source/Core` | formats, ring SPSC sans verrou, encodeur exact float ↔ entier, littéraux UTF-8 |
| `Source/Audio` | décodeurs WAV / RF64 / BWF, AIFF / AIFF-C, FLAC, ALAC (MP4), WavPack (PCM, flottant, hybride .wvc, DSD), DSF, DFF, MP3 / Vorbis / Opus (avec pertes) |
| `Source/DSP` | DSD → PCM (FIR à tables, 150 dB), rééchantillonneur polyphase L/M (160 dB), requantification TPDF, DoP, décodeur DST, modulateur PCM → DSD, égaliseurs (OPRA, paramétrique), convolution FIR 64 bits (partitionnée, pffft) |
| `Source/Engine` | plan de lecture, moteur (fil de décodage → ring → fil audio), chaîne DSP, Signal Path |
| `Source/Output` | sorties : JUCE (CoreAudio + Hog Mode, ALSA, WASAPI partagé), `win/` WASAPI exclusif et ASIO natifs, DAC virtuel |
| `Source/Library` | SQLite, tags, scanner + veille, paroles locales (LRC / TXT, tags) |
| `Source/Providers` | flux HTTP progressifs, UPnP / DLNA, Qobuz, Tidal (DASH fMP4), Spotify, YouTube Music, fusion |
| `Source/GUI` | interface (fond, verre, barre latérale, pages, En cours, paroles, Signal Path, mini-lecteur, fenêtre Réglages + tableau de bord, assistant, vue immersive, dessins des DAC) |
| `Source/Remote` | Aura Remote : serveur HTTP local, jeton, API JSON (la web app est `Resources/remote/index.html`) ; pont local Stream Deck (127.0.0.1, SSE + POST) |
| `Source/Platform` | touches multimédia, mesures système (CPU, RAM), anti-veille, pont AuraEngine X |
| `Resources/i18n` | dictionnaire anglais `en.json` (clé = texte français) ; `tools/i18n_check.py` liste les textes sans traduction |
| `Source/Ext` | thèmes, plug-ins JS et DSP, analyseur (spectre, VU, oscilloscope) |
| `Themes`, `Plugins` | 2 thèmes, 2 plug-ins d'interface, 1 plug-in DSP d'exemple |
| `ThirdParty/alac` | codec ALAC d'Apple (Apache 2.0), endianness corrigée pour arm64 |
| `ThirdParty/qrcodegen` | générateur de QR codes de Project Nayuki (MIT) |
| `ThirdParty/pffft` | FFT en double précision de la convolution FIR (licence de type BSD) |
| `ThirdParty/wavpack` | WavPack 5.9.0 : PCM, flottant, hybride `.wvc`, DSD natif, tags APEv2 (BSD-3-Clause) |
| `ThirdParty/opus`, `ogg`, `opusfile` | Opus 1.6.1, libogg 1.3.6, opusfile 0.12 sans HTTP (Xiph.Org, BSD-3-Clause) |
| `ThirdParty/monocypher` | Ed25519 des clés de licence hors ligne (BSD-2 / CC0) |
| `Resources/opra` | instantané de la base OPRA de profils casque (CC BY-SA 4.0), `tools/opra_snapshot.py` |
| `tools` | dictionnaire (`i18n_check.py`), instantané OPRA, icône, générateur de clés `nx_keygen.cpp` (non livré) |

### Le chemin bit-perfect

1. Le décodeur rend les entiers tels quels, justifiés à gauche dans un `int32` (un échantillon 24 bits *k*
   devient *k* << 8). Le flottant n'apparaît que pour les sources flottantes ou avec pertes.
2. Le **plan** de chaque piste choisit le transport : PCM à la fréquence du fichier, DSD natif, DoP, ou une
   conversion explicite (sinc, DSD → PCM) quand le DAC l'exige ou que vous la demandez.
3. Un **fil de décodage** remplit un ring sans verrou (8 Mo). Les changements de piste, seeks et changements
   de format voyagent dans une seconde file d'événements qui porte la position absolue dans le ring : le fil audio
   change de piste à l'échantillon près et jette les données périmées après un seek, sans verrou ni allocation.
4. Deux pistes au même format s'enchaînent sans rouvrir le DAC (gapless, filtres continus) ; un autre format
   rouvre le DAC à la frontière exacte.
5. Le volume, le DSP et les conversions ne s'appliquent que lorsqu'ils sont actifs (volume < 100 %, plug-in,
   suréchantillonnage) ; ils passent par du 64 bits et un dither TPDF vers la résolution du DAC.
6. **Sorties** :
   - **WASAPI exclusif** et **ASIO** (Windows) écrivent les entiers directement dans les tampons du pilote (16,
     24, 24 dans 32, 32 bits). ASIO bascule en **DSD natif** (`kAsioSetIoFormat`) quand le pilote le propose.
   - **CoreAudio** (macOS) prend le **Hog Mode**, choisit le format physique entier le plus profond à la fréquence
     voulue et désactive le mixage. L'IOProc est en float : chaque entier est envoyé comme *k*/2³¹, que le HAL
     reconvertit exactement (24 bits significatifs). Les sources 32 bits entiers y sont donc limitées à 24 bits.
   - **ALSA** (Linux) : périphériques `hw:` (exclusifs), avec l'encodeur exact adapté à la règle de conversion de JUCE.
   - Le WASAPI partagé reste proposé en secours ; le Signal Path le signale (« mixeur du système »).

Le **Signal Path** classe chaque étape : *Bit-perfect* (violet), *Amélioré* (traitement volontaire),
*Haute qualité* (sans perte mais modifié), *Qualité réduite* (source avec pertes, mixeur du système). Cliquez sur
le badge de qualité de la barre de lecture.

## Sources

| Source | Accès | Moteur bit-perfect |
|---|---|---|
| Fichiers locaux, SMB / NFS montés | dossiers surveillés (mtime des dossiers, scan complet toutes les 10 min) | oui |
| Google Drive (Premium) | votre propre client Google (gratuit, `drive.readonly`), dossiers de « Mon Drive », « Partagés avec moi » et des Drive partagés ; synchronisation au lancement, toutes les 30 min et à la demande ; mode d'emploi : [docs/GOOGLE-DRIVE.md](docs/GOOGLE-DRIVE.md) | oui (requêtes Range, cache disque borné) |
| NAS UPnP / DLNA | découverte SSDP au lancement (M-SEARCH MediaServer + ContentDirectory, répétée, et écoute des annonces), serveurs mémorisés d'une session à l'autre, ou adresse IP du NAS (M-SEARCH unicast, utile si le réseau filtre le multicast) ; dossiers en grille avec pochettes, « Lire ce dossier », import dans la bibliothèque | oui (flux HTTP, reprise par Range) |

Testé avec un faux serveur qui se comporte comme les vrais (pages plafonnées, plusieurs `<res>`, erreurs SOAP).
Serveurs visés : MinimServer, Asset UPnP, Synology Media Server, QNAP, JRiver, Jellyfin, foobar2000. Sous macOS,
le système demande l'autorisation « Réseau local » la première fois que vous ouvrez la page NAS (aucun scan au
démarrage) : acceptez-la, sinon aucun serveur n'apparaît. L'app est signée ad hoc avec un identifiant fixe
(`com.nextdsp.aura`) pour que macOS retienne la réponse ; une nouvelle version téléchargée peut la redemander une fois.

Les connecteurs de streaming restent dans le code (`Source/Providers/StreamingProviders.*`, tests 205 et 207) ;
avec `-DNX_ENABLE_STREAMING=ON` ils reviennent dans la barre latérale. Aura n'extrait aucun identifiant des
applications des services et ne contourne aucune protection.

Paroles : fichier `.lrc` ou `.txt` à côté du morceau, puis tags (ID3 SYLT / USLT, Vorbis LYRICS, MP4 ©lyr). Aucun service en ligne.

Identifiants des services (si le streaming est réactivé) : options CMake ou secrets GitHub `NX_SPOTIFY_CLIENT_ID`,
`NX_QOBUZ_APP_ID`, `NX_QOBUZ_APP_SECRET`, `NX_TIDAL_CLIENT_ID`, `NX_TIDAL_CLIENT_SECRET`.

## Utilisation

| Action | Touche |
|---|---|
| Lecture / pause | Espace |
| ± 10 s | ← / → |
| Piste précédente / suivante | Cmd/Ctrl + ← / → |
| Rechercher | Cmd/Ctrl + F |
| Paroles | Cmd/Ctrl + L |
| Mini-lecteur | Cmd/Ctrl + M |
| Page précédente / suivante (‹ ›) | Cmd/Ctrl + [ / ], ou Alt + ← / → |
| Touches multimédia du clavier (lecture, suivant, précédent) | aussi quand Aura est en arrière-plan |
| Masquer / afficher la barre latérale | Cmd/Ctrl + B |
| Boucle A-B : début / fin / arrêt | I / O / L |
| Vue immersive (plein écran) | F, Échap pour sortir |
| Réglages | Cmd/Ctrl + , (ou la roue crantée en haut à droite) |

Volume : à 100 % le flux reste bit-perfect ; en dessous, volume numérique 64 bits + dither. Double-clic sur un
morceau pour le lire, clic droit pour la file d'attente, l'album, l'artiste, les crédits.

**Premier démarrage** : un assistant en 4 étapes (langue et thème, disposition, matériel détecté avec son profil
optimal en un clic, dossier musical et NAS / Jellyfin). Il se relance depuis Réglages › Profil & Apparence.

**Bibliothèque** (barre latérale › Local) : pastilles Albums · Artistes · Pistes · Genres · Ajouts récents, puis les
filtres de qualité DXD (≥ 352,8 kHz) · DSD · Hi-Res (> 48 kHz ou > 16 bits) · CD (16 bits, 44,1 / 48 kHz), avec le
nombre de morceaux. **Favoris** : cœur sur chaque morceau, clic droit › Ajouter aux favoris sur un album.
**Playlists** : clic droit › « Ajouter à une playlist » sur un morceau ou un album entier (ou une sélection d'albums,
Cmd / Ctrl + clic, Maj + clic), ou glisser-déposer sur une playlist de la barre latérale (sur « Playlists » : nouvelle
playlist). **Artistes** : photos en médaillons, page avec bannière, biographie et discographie de la bibliothèque
(Wikipédia sous CC BY-SA 4.0, et TheAudioDB uniquement avec votre clé API personnelle ; source affichée, seul le nom de
l'artiste est envoyé, réponses gardées 30 jours, désactivable).
**NAS / Jellyfin** : badge « NAS » (ou « JELLYFIN ») à côté du format ; clic droit › Retirer de la bibliothèque (un
album, une sélection, tous les albums d'un serveur) ; Réglages › Bibliothèque & Réseau › « Retirer les indisponibles » ou
« Purger le NAS ». Les fichiers restent sur le serveur.

**Réglages** (roue crantée) : fenêtre par-dessus l'interface. L'onglet Audio & Système commence par le tableau de
bord : carte ORDINATEUR (système, RAM et CPU en direct, Memory Play, veille) reliée à la carte PÉRIPHÉRIQUE AUDIO
(dessin du DAC, matrice des fréquences : plein = accepté, contour = DSD en DoP, halo = en cours) par le type de
liaison (intégré, USB, réseau) et le cadenas d'accès exclusif.

**Barre de lecture** : à droite, la miniature du DAC et son profil (menu : les profils Anubis / RME, ou bit-perfect /
DSD -> DXD / suréchantillonnage pour un autre DAC) ; le badge de qualité ouvre le Signal Path (diodes colorées :
Source → Décodage → Moteur Aura 64 bits / Memory Play → Sortie exclusive → DAC + profil) ; le bouton Outils Studio
(mono L+R, solo Mid ou Side, inversion de phase Ø, Smart Crossfeed, « Analyser / Convertir dans AuraEngine X »), les
paroles, la file d'attente et la Vue immersive (un trait d'accent sous le bouton actif) ; le menu « ••• » regroupe la
minuterie de veille, Studio View et le mini-lecteur (un point sur « ••• » quand la minuterie ou le mini-lecteur est actif).

**Memory Play** (actif par défaut) : chaque fichier local est copié en RAM dès le début de la lecture (en arrière-plan,
la musique démarre tout de suite) ; plus d'accès disque pendant l'écoute. Limite par fichier réglable (1,5 Go par
défaut). **Veille** : macOS et Windows restent éveillés pendant la lecture (l'écran peut s'éteindre).

**Outils Studio** : contrôles d'écoute en 64 bits. Ils font sortir du bit-perfect (le Signal Path l'indique) ; tant
qu'un outil est actif, le DSD est converti en DXD pour qu'il s'applique. Rien n'est mémorisé d'une session à l'autre.
**AuraEngine X** : clic droit › « Analyser / Convertir dans AuraEngine X » ouvre les fichiers locaux dans
l'application (emplacement détecté ou choisi dans Réglages › Lecture & Volume › Outils Studio).

**Vue immersive** (F) : fond animé aux couleurs de la pochette, pochette HD, paroles synchronisées, forme d'onde
cliquable (calculée en arrière-plan), infos DSD / DXD, VU-mètres et spectre en option. Le menu ⊞ choisit la
disposition et les widgets ; les thèmes (`immersive.json`, variables `--nx-immersive-*`) et les plug-ins
(`nx.ui.setLayout({ immersive: … })`, emplacement `immersive.overlay`) peuvent la modifier (voir `docs/THEMES.md`).
Pochettes animées (Réglages › Immersive & Paroles, ou le bouton à côté du menu de la Vue immersive, désactivées par
défaut) : `cover` / `folder` .webp ou .gif animés dans le dossier de l'album, à défaut tout autre .webp / .gif animé de ce
dossier (WebP avant GIF, puis par nom ; en-têtes seulement, 24 fichiers au plus, albums locaux). Un point sur le bouton
signale qu'il y en a une. WebP décodé image par image, GIF seulement sous 64 Mo décompressés (sinon la suivante) ; sinon
un lent mouvement de la pochette, recadrée au centre. Toujours fixes en mode Streamer.

**Aura Remote** (icône téléphone en haut à droite, ou Réglages › Bibliothèque & Réseau › Aura Remote) : activez, puis scannez le QR code avec un
téléphone du même réseau Wi-Fi. La page web pilote lecture, position, volume (verrouillé à 100 % avec la sécurité RME),
boucle A-B, profils Anubis / RME, et lance un album ou un morceau de la bibliothèque. Le lien contient un jeton
aléatoire ; « Nouveau code » révoque les appareils déjà connectés. Le serveur ne tourne qu'à la demande (HTTP en
clair sur le réseau local : à n'activer que sur un réseau de confiance).

**Profils matériel** (Réglages › Audio & Sortie DAC › Profil matériel, détection automatique par le nom du périphérique) :

| Interface | Profil | Ce qu'il fait |
|---|---|---|
| Merging Anubis / RAVENNA (MT VAD) | Studio DXD Reference *(défaut)* | DSD64 à DSD512 -> DXD 352,8 kHz (FIR phase linéaire 64 bits, gain 0 / +3 / +6 dB + limiteur −0,2 dBFS) ; PCM bit-perfect ; aucun DoP sur le réseau |
| | Analog Warmth | DSD et PCM -> DXD 352,8 / 384 kHz, filtre à phase minimale (sans pré-écho), harmonique paire −90 dB et −0,5 dB au-dessus de 18 kHz (débrayable) |
| | Pure DoP 1-Bit | DoP 1.0, tampon 2048, 2 canaux, 1,5 s de silence DoP à chaque changement de fréquence (verrouillage PTP) |
| RME ADI-2 (USB) | Horloge DoP Haute Précision *(défaut)* | DoP (jusqu'au DSD256 si l'ADI-2 annonce la fréquence), synchro 150 ms, PCM bit-perfect, option « Sécurité DSD Direct » (volume logiciel verrouillé à 100 %) |
| | AKM Velvet DXD | DSD -> DXD 352,8 kHz +6 dB, phase minimale : l'EQ, le loudness et le crossfeed de l'ADI-2 restent utilisables |

Le badge de la barre de lecture affiche le chemin actif : `DSD64 → DXD 352,8 kHz [Anubis Ref]`, `PCM 44,1 → DXD [Warm]`,
`DSD128 DoP [RME Bit-Perfect]`.

**Boucle A-B** : bouton [A-B] à côté de Répéter (1er clic = A, 2e = B et boucle, 3e = arrêt), touches I / O / L, marqueurs
A et B déplaçables sur la barre de progression. La boucle se fait dans le décodeur : le périphérique n'est jamais arrêté
ni reconfiguré ; fondu de 4 ms en PCM, coupure sur des mots DoP entiers en DSD. Poser ou retirer la boucle relit une fois
le tampon depuis la position de lecture (≈ 150 ms).

**Touches multimédia et « À l'écoute » du système** : macOS (`MPRemoteCommandCenter` / `MPNowPlayingInfoCenter`,
Centre de contrôle, Touch Bar, casques) et Windows (`SystemMediaTransportControls` : touches du clavier, panneau du
volume, écran de verrouillage) reçoivent le titre, l'artiste, l'album, la durée, la position et la pochette.

**Hors-ligne** : sur un morceau d'un NAS / Jellyfin, l'icône ↓ (ou clic droit › Télécharger pour l'écoute hors-ligne,
ou « Télécharger » sur un album / un dossier du NAS) copie le fichier original en arrière-plan dans le dossier choisi
dans Réglages › Bibliothèque & Réseau › Téléchargements (par défaut `Musique/Aura`, rangé Artiste / Album). La progression s'affiche dans
la liste et en bas de la barre latérale ; le morceau rejoint ensuite la bibliothèque avec la mention « Hors-ligne ».

**Paroles** : fichier `.lrc` / `.txt` à côté du morceau, puis tags (SYLT synchronisé, USLT, LYRICS, ©lyr). Aucune
requête en ligne.

**Apparence (Personnalisez Aura)** : Sombre / Clair / Système (suit le système), couleur d'accent en pastilles (émeraude NX
#00F5A0 par défaut, assombrie automatiquement sur thème clair) ; dispositions Net, Minimal, Lecteur en haut et densité
de la barre d'écoute (Confortable, Compact, Compact intégré au bord de la fenêtre), dans l'assistant et les réglages.
**AURA DSP** (Aura Precision Audio Control, bouton Studio de la barre de lecture ou en-tête) : source, gestion du headroom
(automatique sur le pic de la courbe combinée, jamais d'écrêtage), conversion vers DXD, crossfeed, égaliseur casque et
égaliseur paramétrique (cumulables, en série en 64 bits), polarité, monitoring Mono / Mid / Side.
*Égaliseur casque* : liste avec recherche (Sennheiser Momentum M2 / M2 CL, HD 650, HD 600, HD 800 S, Beyerdynamic
DT 1990 Pro, Focal Clear MG, EarSonics EM32, et les courbes studio Chaleur, Clarté, Écoute de nuit).
*Égaliseur paramétrique* : 7 bandes (Bass, Band 1-5, Treble ; types réglables sur Band 1 et 5), potentiomètres (glisser,
molette, valeur saisie), poignées sur la courbe (glisser = fréquence / gain, molette = Q), réinitialiser, copier la
courbe du casque actif, presets utilisateur dans `settings.json`. L'en-tête montre le témoin Bit-Perfect et le profil
actif, contourné ou réactivé d'un clic.
**Thèmes de la communauté** : un thème tient dans un seul fichier `.json` (format dans `docs/THEMES.md`, exemples dans
`CommunityThemes/`) ; Importer / Exporter dans Réglages › Profil & Apparence ; Aura Remote suit le thème actif.
**Liens officiels** : boutique et Discord dans `Source/Core/Links.h` (ou `purchaseUrl` / `discordUrl` dans
`settings.json`) ; les boutons Discord restent masqués tant que l'invitation n'est pas renseignée.
**Thèmes livrés** : NX Emerald, Aura Neon, Glass Rose, Pure Light (clair, givré), Solar Amber, Cobalt Minimal,
et le thème caché ZEYN (verre givré noir & blanc, triple clic sur le logo).
**Navigation** : ‹ › en haut à gauche, Cmd/Ctrl + [ / ], Alt + ← / →, Retour arrière (hors champ de texte), boutons
latéraux de la souris ; Cmd/Ctrl + B masque la barre latérale.
**Mode Streamer / Gaming** : extensions visuelles coupées (grisées dans Extensions, rétablies à la sortie du
mode), fond et visualiseurs au repos (1 image / s en arrière-plan) ; horloge, barre de progression et contrôles restent
fluides, le moteur audio n'est jamais touché. Overlay « Now Playing » à capturer dans OBS, et `now_playing.txt` /
`now_playing_cover.jpg` écrits par un fil de travail dans le dossier de données à chaque changement de morceau.
**Aura Remote** reprend le thème d'Aura (couleurs exactes, clair ou sombre) et garde thème et recherche après un
rechargement de la page.
**Extensions** (barre latérale › Personnaliser ; l'onglet « Plugins utilisateur › » mène au catalogue) : chaque thème et chaque plug-in est une carte avec un
aperçu en direct ; un clic sur l'interrupteur l'active ou le désactive, un clic sur un thème l'applique.
**Plugins utilisateur** : le *Catalogue* propose des plug-ins en plus livrés avec Aura (Oscilloscope,
Spectrogramme, Crêtes-mètre numérique, Horloge & session d'écoute, DSP Tonalité & balance) ;
« Installer » les copie dans votre dossier et les active. *Installés* liste vos plug-ins, avec « Importer un plugin… »
(dossier ou .zip) et l'ouverture du dossier.

Thèmes : `docs/THEMES.md`. Plug-ins : `docs/PLUGINS.md`.

### Elgato Stream Deck (touches et molettes Stream Deck+)

1. Aura › Réglages › Bibliothèque & Réseau › Stream Deck : activer « Pont local Stream Deck (127.0.0.1) » (Free et
   Premium). Le pont n'écoute que sur cet ordinateur ; le port et un jeton renouvelé à chaque lancement sont écrits dans
   `streamdeck.json` du dossier Aura (lisible par vous seul), supprimé quand le pont s'arrête.
2. Installer `AuraPlayer.streamDeckPlugin` (artefact « AuraPlayer-StreamDeck » de la CI) par un double-clic : Stream
   Deck 7.1 ou plus récent, macOS 13+ ou Windows 10+.
3. Glisser les actions de la catégorie « Aura Player » : le plugin se connecte seul et se reconnecte quand Aura démarre
   ou redémarre. Hors ligne, les touches affichent « Aura fermé / ou pont désactivé ».

| Action | Touche | Molette Stream Deck+ |
|---|---|---|
| Télémétrie audio | DXD 384 kHz, DSD256 DoP, 24 / 96 kHz ; Bit-Perfect / DSP actif ; DAC ; préampli | format sur le bandeau |
| Module AURA DSP | OPRA, EQ 20 bandes, FIR, E9DS, Smart Comfort, Stage Air, Crossfeed, Auto-Headroom, polarité, profils par DAC | — |
| Écoute | Stéréo / Mono / Mid / Side (cycle ou direct) | parcourir, clic = Stéréo |
| Préréglage AURA DSP | un préréglage, Bit-Perfect ou le suivant, « * » si modifié | parcourir, clic = appliquer |
| Conversion | Natif, DXD, XZ Automatic, PCM -> DSD64 / 128 / 256 | parcourir, clic = appliquer |
| Sortie DAC & moteur | un DAC, mode exclusif, Memory Play, profil Anubis / RME / FiiO | parcourir les DAC, clic = choisir |
| ReplayGain | Off / Album / Piste / Auto et gain appliqué | — |
| Minuterie de veille | 15 / 30 / 45 / 60 min, compte à rebours, appui long = arrêt | ± 5 min, clic = activer / arrêter |
| Volume | Volume + / − / Muet (0,5 ou 1 dB) ; « FIXE » en DoP / DSD Direct | dB fins, clic = muet |
| Transport & favori | lecture / pause (pochette en option), précédent, suivant, stop, aléatoire, répétition, favori | ± 5 s, clic = lecture / pause |
| Boucle A-B & paroles | A, A ↔ B, arrêt ; paroles ; décalage ± 100 ms | décalage ± 100 ms, clic = zéro |
| Vues & visuels | Vue immersive, style, Studio View, lecteur flottant, pochettes animées, mode Streamer | 5 styles, clic = Vue immersive |

En Aura Free, les fonctions Premium portent un badge PRO et ne changent rien (aucune fenêtre ne s'ouvre dans Aura).
Le volume n'est jamais modifié quand il est verrouillé ; à 0 dB il revient exactement au volume fixe bit-perfect.
Plugin : `extras/streamdeck-plugin` (SDK Elgato v2, Node 24 ; `npm install`, `npm test`, `npm run build`, `npm run pack`).
API du pont : `/api/streamdeck/events` (SSE), `/state`, `/cmd`, `/cover` (voir `Source/Remote/StreamDeckBridge.h`).

## Limites connues

- **Matériel** : développé et testé sous Linux sans carte son. Les sorties WASAPI exclusif et ASIO sont compilées
  et liées avec le compilateur croisé llvm-mingw, la partie macOS (Hog Mode, format physique) n'a pas pu être
  compilée ici : la CI macOS / Windows est la première vraie compilation de ces fichiers, et un essai avec un DAC
  (RME ADI-2, Merging) reste à faire.
- **DSD** : le DoP suppose un DAC qui reconnaît les marqueurs.
- **Formats** : AAC seulement sous macOS (décodeur système) ; pas d'APE ni de MQA.
- **Streaming** : retiré de l'interface pour l'instant. Qobuz et Tidal demandent un accès partenaire (la clé
  « Third party » de Tidal ne donne que des extraits de 30 s) ; Spotify ne délivre pas de flux audio aux applications
  tierces.
- **NAS** : seek dans un flux HTTP : attend que l'octet visé soit téléchargé. La découverte multicast n'est pas
  testable en CI (le test utilise le M-SEARCH unicast) ; essai réel avec un NAS à faire.
- **Google Drive** : `.cue` et images SACD `.iso` ignorées sur Drive ; pas de copie hors ligne ; testé sur un faux
  Google (OAuth, Drive v3, Range) : un essai avec un vrai compte reste à faire.
- **Shaders GLSL** : rendu OpenGL non testé sur ce banc (pas de GPU) ; le dégradé de repli l'est.
- **Interface** : rendue hors écran et lancée sous X virtuel ; une séance d'utilisation réelle reste à faire.
- **v1.0** : Aura Remote et les mesures du tableau de bord passent le banc d'essai sur les trois systèmes (CI) ;
  l'anti-veille (macOS, Windows) n'est pas testée automatiquement et n'existe pas sous Linux. Les infos d'artistes demandent un accès à
  TheAudioDB / Wikipédia (testées sur un faux serveur). L'anglais couvre l'interface ; quelques messages d'erreur
  internes restent en français. Le pont AuraEngine X ouvre les fichiers dans l'application (pas d'options de
  conversion transmises en ligne de commande).
  Pas de bord de fenêtre personnalisé (barre de titre native).

## Publier une mise à jour

1. Changer la version dans `CMakeLists.txt` (`project(NXPlayer VERSION 1.0.1 ...)`), committer, puis créer le tag
   `v1.0.1` : la CI compile macOS / Windows / Linux et publie les archives dans une Release GitHub.
2. Une fois les archives en ligne, modifier `version.json` dans le dépôt public `Lennymendes/nx-audio-releases`
   (Aura le lit sur https://raw.githubusercontent.com/Lennymendes/nx-audio-releases/main/version.json) :
   ```json
   {
     "latestVersion": "1.0.1",
     "releaseNotes":   ["• Correction de …", "• Nouveau : …"],
     "releaseNotesEn": ["• Fixed …", "• New: …"],
     "downloadUrlMac":   "https://…/NXPlayer-macOS.zip",
     "downloadUrlWin":   "https://…/NXPlayer-Windows.zip",
     "downloadUrlLinux": "https://…/NXPlayer-Linux.tar.gz",
     "mandatory": false
   }
   ```
3. Au lancement suivant (3 s après), chaque Aura lit ce fichier et, si la version est plus récente, ouvre une
   fenêtre « Mise à jour disponible » avec les nouveautés : **Mettre à jour** (ouvre le téléchargement pour son
   système), **Pas maintenant**, **Ignorer cette version**. `"mandatory": true` retire « Ignorer ». La licence et les
   réglages sont conservés. L'adresse du fichier se change avec le réglage `updateUrl` (par ex. sur votre site).

### macOS : signature Developer ID et notarisation

Aura.app est toujours signée (ad hoc, identifiant `com.nextdsp.aura`, Hardened Runtime, entitlements
`packaging/macos/Aura.entitlements` : seule exception `com.apple.security.cs.disable-library-validation`, pour les
plug-ins DSP natifs de tiers dans `Plugins/DSP/`). Le banc d'essai tourne donc sous le même runtime que la version
publiée. Pour une app acceptée par Gatekeeper, ajouter dans les secrets du dépôt GitHub :

| Secret | Contenu |
|---|---|
| `APPLE_CERTIFICATE_P12` | le certificat « Developer ID Application » + sa clé, exportés en .p12 puis encodés en base64 |
| `APPLE_CERTIFICATE_PASSWORD` | le mot de passe du .p12 |
| `APPLE_ID` | l'identifiant Apple du compte développeur |
| `APPLE_TEAM_ID` | l'identifiant d'équipe (10 caractères) |
| `APPLE_APP_PASSWORD` | un mot de passe pour app (appleid.apple.com) |

Avec les 5 secrets, la CI signe les bibliothèques puis l'app (`--options runtime --timestamp`), vérifie
(`codesign --verify --deep --strict`), notarise (`notarytool --wait`), agrafe le ticket dans l'app
(`stapler staple`) puis crée l'archive. Sans eux, l'étape s'annonce et passe : rien ne bloque.

## Licences

Aura est un logiciel propriétaire : © 2026 NextDSP (ZEYN), tous droits réservés (`LICENSE`).
Le kit de plug-ins DSP (`Source/Ext/nxplayer_dsp.h`) et les plug-ins d'exemple restent sous MIT. Il s'appuie sur :
- **JUCE 8** : licence commerciale JUCE (obligatoire pour vendre un binaire propriétaire).
- **SDK ASIO** (optionnel, non fourni) : licence Steinberg ou GPLv3. Un binaire compilé avec ASIO suit l'une d'elles.
- **ALAC** (Apple, Apache 2.0), **SQLite** (domaine public), **QuickJS** (MIT, via JUCE), **QR Code generator**
  (Project Nayuki, MIT), **Monocypher**, **libwebp**, **stb_image**, et les bibliothèques intégrées à JUCE.

Détails : `THIRD_PARTY_NOTICES.md` ; textes complets : `Licences.txt` (aussi affiché dans Réglages › Intégrations & Licence › À propos).
