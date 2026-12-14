// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// What every UI component can reach: the services and the navigation / playback actions.
#pragma once

#include "../Core/Perf.h"
#include "../Library/Library.h"
#include "../Engine/PlaybackEngine.h"
#include "SleepTimer.h"
#include "../Integrations/DiscordPresence.h"
#include "../Ext/ThemeEngine.h"
#include "../DSP/HeadphoneEq.h"
#include "../DSP/StudioTools.h"
#include "../DSP/ConvolutionFir.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace nx
{

class UnifiedMediaProvider;
class PluginManager;
class AudioAnalyzer;
class ArtworkCache;
class LibraryScanner;
class DownloadManager;
class ArtistInfoService;
class RemoteServer;
class StreamDeckBridge;
class DspPresets;
struct StudioToolsState;
struct E9dsState;
struct StageAirState;
class TrackAnalyzer;
struct TrackAnalysis;
class LicenseManager;
class UpdateChecker;

/** Why the "Premium" window is shown (Aura Free). */
enum class UpsellReason { StudioMaster, ExclusiveMode, DeviceProfiles, Remote, MetadataEditor,
                          DspPremium,        // FIR, E9DS / Smart Ear Comfort, Stage Air, named presets, profiles per DAC
                          Nas, StudioView, ImmersiveStyle, DxdUpsampling, PcmToDsd, GoogleDrive };

enum class PageId { Home, Search, RecentlyAdded, Albums, AlbumDetail, Artists, ArtistDetail, Songs, Playlists, PlaylistDetail,
                    Source, NowPlaying, Settings, Marketplace, UserPlugins,
                    Library,        // a = pill: albums | artistes | pistes | genres | recents | dxd | dsd | hires | cd
                    Genre,          // a = genre
                    Favourites };

struct PageRequest
{
    PageId page = PageId::Home;
    juce::String a, b;        // album artist / album, artist, playlist id, source id (+ NAS folder), search text, tab
    juce::String c;           // album: its source group ("local", "nas", "gdrive"; empty: every copy)
    bool operator== (const PageRequest& o) const noexcept { return page == o.page && a == o.a && b == o.b && c == o.c; }
    bool operator!= (const PageRequest& o) const noexcept { return ! operator== (o); }
};

struct AppSettings
{
    juce::File file;
    juce::var root { new juce::DynamicObject() };

    void load()                { auto v = juce::JSON::parse (file); if (v.isObject()) root = v; }
    void save() const          { file.getParentDirectory().createDirectory(); file.replaceWithText (juce::JSON::toString (root)); }
    juce::var get (const juce::String& k, const juce::var& def = {}) const { return root.getProperty (k, def); }
    void set (const juce::String& k, const juce::var& v) { root.getDynamicObject()->setProperty (k, v); save(); }
};

class AppContext
{
public:
    virtual ~AppContext() = default;

    virtual Library& library() = 0;
    virtual PlaybackEngine& engine() = 0;
    virtual UnifiedMediaProvider& providers() = 0;
    virtual ThemeManager& themes() = 0;
    virtual PluginManager& plugins() = 0;
    virtual AudioAnalyzer& analyzer() = 0;
    virtual ArtworkCache& artwork() = 0;
    virtual LibraryScanner& scanner() = 0;
    virtual AppSettings& settings() = 0;
    virtual DownloadManager& downloads() = 0;
    virtual ArtistInfoService& artistInfo() = 0;
    virtual RemoteServer& remote() = 0;
    /** Pont local Stream Deck (127.0.0.1): off by default, kept on between runs. False if it could not start. */
    virtual StreamDeckBridge& streamDeck() = 0;
    virtual bool setStreamDeckEnabled (bool on) = 0;
    virtual StudioToolsState& studioTools() = 0;
    virtual E9dsState& e9ds() = 0;
    /** AURA DSP › Convolution FIR: the imported filters, the chains' state, and the setting (on, filter, trim; saved). */
    virtual FirLibrary& firLibrary() = 0;
    virtual ConvolutionState& convolution() = 0;
    virtual void setConvolution (bool enabled, const juce::String& filterId, double trimDb) = 0;
    virtual StageAirState& stageAir() = 0;
    /** Background scan of the current track (waveform, Peak / RMS / DR); broadcasts a change when one finishes. */
    virtual TrackAnalyzer& trackAnalyzer() = 0;
    /** The current track's analysis (null while scanning, or for streams). */
    virtual std::shared_ptr<const TrackAnalysis> currentAnalysis() = 0;

    const Theme& theme() { return themes().current(); }

    /** Plays a list (local, NAS, Qobuz / Tidal through the engine; Spotify / YouTube handed over). */
    virtual void playTracks (const std::vector<TrackInfo>& tracks, int startIndex) = 0;
    virtual void enqueue (const std::vector<TrackInfo>& tracks) = 0;
    /** Plays a whole collection ("local" = the entire library, "favourites"); shuffle = endless random passes. */
    virtual void playCollection (const juce::String& scope, bool shuffle) = 0;
    virtual const TrackInfo* currentTrack() = 0;
    virtual void navigate (const PageRequest& request) = 0;
    virtual void toggleMiniPlayer() = 0;
    /** Streamer "Now Playing" card in its own small window (for OBS Window Capture). */
    virtual void setNowPlayingOverlay (bool show) = 0;
    virtual bool isNowPlayingOverlayVisible() = 0;
    virtual void setShuffle (bool on) = 0;
    /** Heart of the track being played (player bar, Aura Remote). False when it is not in the library. */
    virtual bool toggleCurrentFavourite() = 0;
    virtual void setRepeat (PlaybackEngine::Repeat mode) = 0;
    virtual bool isShuffle() const = 0;
    virtual PlaybackEngine::Repeat getRepeat() const = 0;
    virtual void applyEngineSettings() = 0;
    /** ReplayGain settings changed (keys rgMode, rgPreamp, rgNoTagPreamp, rgAntiClip, rgDsd): the queue follows at once. */
    virtual void applyReplayGain() = 0;
    virtual juce::StringArray getBackendNames() = 0;
    virtual juce::String getCurrentBackendName() = 0;
    virtual void selectBackend (const juce::String& name) = 0;
    virtual void selectDevice (const juce::String& name) = 0;
    /** Applies a theme at once (hot) and remembers it. id by value: callers often pass a string owned by the control that a theme change rebuilds (the 1.0.0 crash). */
    virtual void applyTheme (juce::String id) = 0;
    /** Community themes: imports a theme file (.json, .nxtheme folder or .zip) into the user's themes and applies it
        (returns its id, or "" with `error`); exports the current theme, accent included, as one .json file. */
    virtual juce::String importThemeFile (const juce::File& file, juce::String& error) = 0;
    virtual bool exportCurrentTheme (const juce::File& destination) = 0;
    /** The file choosers of the two theme buttons (Réglages › Interface). */
    void chooseThemeToImport();
    void chooseThemeExport();
    /** Bug reports: system summary, and the zip of logs written to the desktop (Réglages › À propos). */
    juce::String diagnosticsSummary();
    void exportDiagnostics();
    /** Appearance: "dark", "light" or "system" (follows the OS), and the accent colour
        (transparent = the theme's own). Both are applied at once and remembered. */
    virtual void setAppearance (const juce::String& mode) = 0;
    virtual juce::String getAppearance() = 0;
    virtual void setAccent (juce::Colour accent) = 0;
    virtual juce::Colour getAccent() = 0;
    /** The theme that will be active at the next launch (the running one until a restart). */
    virtual juce::String selectedThemeId() { return theme().id; }
    virtual void showMessage (const juce::String& text) = 0;
    /** User data folder (settings, library, user themes and plug-ins) and bundled resources folder. */
    virtual juce::File userDataDirectory() = 0;
    virtual juce::File resourcesDirectory() = 0;
    /** Remembers the NAS servers found so far (they reconnect at the next launch without discovery). */
    virtual void saveNasServers() = 0;

    /** Studio tools changed: rebuilds the DSP chain (DSD is converted to PCM while a tool is on). */
    virtual void applyStudioTools() = 0;
    /** Headphone EQ of the AURA DSP panel: preset index (-1 = off) and bypass, applied at once and remembered. */
    virtual void setHeadphoneEq (int presetIndex, bool bypass) = 0;
    /** Any headphone profile (OPRA): applied at once; its bands and preamp are saved with it (works without the database). */
    virtual void setHeadphoneProfile (const StudioToolsState::HeadphoneProfile& profile, bool bypass) = 0;
    /** Bypass of the current headphone profile (Aura or OPRA), remembered. */
    virtual void setHeadphoneBypass (bool bypass) = 0;
    /** Parametric EQ (7 bands): applied at once (live, while dragging); `persist` also saves it in settings.json. */
    virtual void setParametricEq (const hpeq::ParametricBands& bands, bool enabled, bool persist) = 0;
    /** E9DS (de-esser): applied at once without rebuilding the chain (the switch ramps in / out), and remembered. */
    virtual void setE9ds (bool enabled, double focusHz, double amountDb, int mode) = 0;
    /** Stage Air (Side-only opening, 64 bits): preset index and intensity 0..1; live, remembered. */
    virtual void setStageAir (bool enabled, int preset, double intensity) = 0;
    /** Auto-Headroom True Peak (AURA DSP / Gestion du headroom): on / off and ceiling (-1,0 or -0,5 dBTP); saved. */
    virtual void setAutoTruePeak (bool on, double ceilingDb) = 0;
    /** Smart Ear Comfort (AURA DSP): automatic E9DS dose per track from its mastering profile; saved. */
    virtual void setSmartComfort (bool on) = 0;
    /** Listening of the studio tools (Mono / Mid / Side, crossfeed, polarity): faded in, remembered. */
    virtual void setListening (StudioToolsState::Monitor monitor, bool crossfeed, bool invertPhase) = 0;
    /** The whole AURA DSP chain as a preset (version 1): engine headroom, listening, both EQs, Stage Air, E9DS, FIR. */
    virtual juce::var captureDspState() = 0;
    /** Applies a whole chain preset as one change (one preamp, one re-plan, no click), saved. Returns a message for the
        interface when part of it could not be applied (a FIR filter deleted since: that stage stays off), else "". */
    virtual juce::String applyDspState (const juce::var& preset) = 0;
    /** Bit-Perfect: every stage off (their settings kept) and the community DSP plug-ins too. Message as above. */
    virtual juce::String applyBitPerfect() = 0;
    /** The chain presets of AURA DSP (built-in and the user's). */
    virtual DspPresets& dspPresets() = 0;
    /** User presets of the parametric EQ, kept in settings.json ("peqPresets"). */
    virtual juce::StringArray getParametricPresetNames() = 0;
    virtual void saveParametricPreset (const juce::String& name) = 0;
    virtual bool loadParametricPreset (const juce::String& name) = 0;
    /** AURA DSP: the "Aura Precision Audio Control" panel (source, headroom, sample rate conversion, filters). */
    virtual void showAuraDsp() = 0;
    /** Artwork full size over the window (click, close button or Esc closes it). */
    virtual void showArtwork (const juce::String& artworkKey, const juce::String& title, const juce::String& subtitle) = 0;
    /** Detailed metadata: one track = its sheet, several = the album sheet. */
    virtual void showDetails (const std::vector<TrackInfo>& tracks, const juce::String& albumTitle = {}) = 0;
    /** Studio View (DR, True Peak, Faux Hi-Res, live spectrum) and Tag & Cover Doctor (Extensions). */
    virtual void showStudioView() = 0;
    /** Sleep timer (Réglages › Audio, moon of the player bar). */
    virtual SleepTimer& sleepTimer() = 0;
    /** The sleep timer menu: 15 / 30 / 45 min, 1 h, end of track / album, a clock time, cancel. */
    virtual void showSleepTimerMenu (juce::Component* anchor) = 0;
    /** The "Choisir l'heure" dialog (hours / minutes). */
    virtual void chooseSleepTime() = 0;
    /** Discord Rich Presence (Réglages › Intégrations): what is playing as the presence sees it, the Client ID
        (built in, or accounts.json › discord › client_id), the connection state, the customisation panel. */
    virtual PresenceInfo currentPresence() = 0;
    virtual juce::String discordClientId() = 0;
    virtual juce::String discordStatus() = 0;
    virtual bool integrationsRunning() = 0;
    virtual void showDiscordCustomizer() = 0;
    virtual void showTagDoctor() = 0;
    /** Paroles › Modifier (sync false) / Synchronisation (true): the editor of the current track's .lrc. */
    virtual void showLyricsEditor (bool sync) = 0;
    /** Moves the current track's lyrics by `ms` (+ = earlier), 0 = back to none; kept per track in the library. */
    virtual void nudgeLyricsOffset (int ms) = 0;
    virtual int getLyricsOffsetMs() = 0;
    /** LRCLIB for the current track (background thread); the lyrics views follow. */
    virtual void searchLyricsOnline() = 0;
    /** The lyrics shown came from LRCLIB (or its cache). */
    virtual bool showsOnlineLyrics() = 0;
    /** Writes the online lyrics as an .lrc next to the audio file (an explicit action only); false with the reason. */
    virtual bool saveOnlineLyricsBeside (juce::String& error) = 0;
    /** Reads the current track's lyrics again (after the editor saved them). */
    virtual void reloadLyrics() = 0;
    /** Official links (shop, Discord community); an empty Discord address hides its buttons. */
    virtual juce::String shopUrl() = 0;
    virtual juce::String discordUrl() = 0;
    void openShop() { juce::URL (shopUrl()).launchInDefaultBrowser(); }
    void openDiscord() { if (discordUrl().isNotEmpty()) juce::URL (discordUrl()).launchInDefaultBrowser(); }
    /** Volume of the player bar, 0..1 (1 = 100 % = bit-perfect). */
    /** Volume asked by a remote / Stream Deck (0..1): ignored while the volume is locked (DoP, RME DSD Direct). */
    virtual void setUserVolume (double v) = 0;
    virtual double getUserVolume() = 0;
    /** The volume slider moved (0..1, 1 = bit-perfect): engine gain + saved; the player bar shows it. */
    virtual void applyUserVolume (double v) = 0;
    /** DoP on the wire or the RME « DSD Direct » profile: the software volume is held at 100 %. */
    virtual bool isVolumeLocked() = 0;
    /** Mute / unmute (back to the previous level). False when the volume is locked. */
    virtual bool toggleMute() = 0;
    /** A-B loop (player bar, keys I / O / L, Aura Remote, Stream Deck): A set, then B; pending A < 0 = none. */
    virtual void markLoopA() = 0;
    virtual void markLoopB() = 0;
    virtual void clearLoop() = 0;
    virtual double getPendingLoopA() = 0;
    virtual void setPendingLoopA (double seconds) = 0;    // the A marker dragged on the seek bar
    /** Aura Remote on / off (QR code in the settings and the top bar). */
    virtual bool setRemoteEnabled (bool on) = 0;
    /** Interface language ("fr" / "en"): rebuilds the visible texts. */
    virtual void setLanguage (const juce::String& code) = 0;
    /** Layout presets of the onboarding / settings: sidebar "wide" | "compact", player "bottom" | "top". */
    virtual void setLayoutOption (const juce::String& key, const juce::var& value) = 0;
    /** The profile (name / avatar) changed: the sidebar shows it. */
    virtual void profileChanged() = 0;
    virtual bool isMiniPlayerOpen() = 0;
    virtual bool isSleepBlocked() = 0;
    /** Streamer / Gaming mode: interface refresh reduced to a minimum (saved in the settings). */
    virtual bool isStreamerMode() = 0;
    virtual void setStreamerMode (bool on) = 0;
    /** Easter egg (three clicks on the logo): adds the hidden ZEYN theme to the list (not applied), remembered. */
    virtual void unlockZeynTheme() = 0;

    //== Free / Premium and updates ==========================================
    virtual LicenseManager& license() = 0;
    virtual bool isPremium() = 0;
    /** Checks and saves a licence key (NXP1-...); false with the reason. */
    virtual bool activateLicense (const juce::String& key, juce::String& error) = 0;
    virtual void deactivateLicense() = 0;
    /** The "Passez à Aura Premium" window (enter a key / buy). */
    virtual void showUpsell (UpsellReason why) = 0;
    /** Google Drive (Premium): sync in the background now (at launch and every 30 min it runs by itself). */
    virtual void syncGoogleDrive() = 0;
    virtual bool isGoogleDriveSyncing() const = 0;
    virtual UpdateChecker& updates() = 0;
    /** userAsked: also says "à jour" / the error; otherwise only an available update is announced. */
    virtual void checkForUpdates (bool userAsked) = 0;
    virtual bool isZeynUnlocked() = 0;
    /** A reassignable shortcut typed in another window (mini player): true if it was one. */
    virtual bool handleShortcutKey (const juce::KeyPress&) { return false; }
    /** First-run assistant (also from Réglages › Interface). */
    virtual void showOnboarding() = 0;
    virtual void setImmersive (bool on) = 0;
    /** Analyse / convert in AuraEngine X (local files). */
    virtual void sendToAuraEngine (const std::vector<TrackInfo>& tracks) = 0;
    /** "NAS", "Jellyfin" or the server name for a track / album source ("upnp:<udn>"); empty for local files. */
    virtual juce::String networkSourceLabel (const juce::String& source) = 0;

    /** The blurred artwork behind the window (for glass panels), in main-window coordinates. */
    virtual const juce::Image& backdrop() = 0;
    virtual juce::Component* backdropOwner() = 0;
    /** Layout overrides requested by plug-ins / settings. */
    juce::var layout { new juce::DynamicObject() };
};

} // namespace nx
