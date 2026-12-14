// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Library, search, sources and settings pages.
#pragma once

#include "Widgets.h"
#include "../Providers/MediaProvider.h"
#include "../Providers/UpnpProvider.h"
#include "../Providers/GoogleDriveProvider.h"
#include "../Library/ArtistInfo.h"
#include <map>

namespace nx
{

/** Title (or album hero) + optional album grid + optional track list. Most library views. */
class ListingPage : public ScrollPage, private juce::ChangeListener
{
public:
    explicit ListingPage (AppContext& c);
    ~ListingPage() override;
    void layoutContent (int width) override;
    void refresh() override;

    std::function<void (ListingPage&)> loader;
    juce::String title, subtitle, listTitle, gridTitle;
    juce::String heroArtwork;           // album detail: big artwork on the left of the title
    juce::String heroArtist;            // album detail: artist (blue, clickable)
    juce::String heroGroup;             // album detail: which copy (local, nas, gdrive)
    bool hero = false;
    std::vector<TrackInfo> heroTracks;  // what "Lire" / "Aléatoire" play
    juce::String collection;            // "local" | "favourites": Lire / Aléatoire play the whole collection (endless shuffle)
    bool hasPlayRow() const { return hero || ! heroTracks.empty() || collection.isNotEmpty(); }
    AlbumGrid grid;
    TrackList list;
    PluginSlot* topSlot = nullptr;
    juce::String ctaText;               // empty-state call to action
    std::function<void()> ctaAction;
    PillBar pills;                      // library filters (shown when it has pills)
    bool showPills = false;
    PillBar sourcePills;                // library: Toutes / Local / NAS / Google Drive (when a network source has tracks)
    bool showSourcePills = false;
    bool showViewBar = false;           // card size S / M / L, grid / list toggle and sort (Home, Local)
    juce::String artistName;            // artist page: banner, photo and biography

    /** Artist page header (photo, banner, biography from TheAudioDB / Wikipedia). */
    class ArtistHeader : public juce::Component, private juce::ChangeListener
    {
    public:
        explicit ArtistHeader (ListingPage& p);
        ~ArtistHeader() override;
        void setArtist (const juce::String& name, int albums, int tracks);
        int heightForWidth (int width) const;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        bool hasBio() const { return meta.has_value() && meta->bio.isNotEmpty(); }
        bool hasPhoto() const { return meta.has_value() && meta->imageUrl.isNotEmpty(); }
    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        ListingPage& page;
        juce::String name;
        int albumCount = 0, trackCount = 0;
        std::optional<ArtistMeta> meta;
        bool expanded = false;
        juce::Rectangle<int> moreButton;
    };
    ArtistHeader artistHeader { *this };

    /** Album view controls, saved in the settings: albumSize (S|M|L), albumView (grid|list), albumSort. */
    class ViewBar : public juce::Component
    {
    public:
        explicit ViewBar (ListingPage& p);
        void resized() override;
        void sync();   // buttons from the settings
        juce::TextButton small { "S" }, medium { "M" }, large { "L" };
        IconButton viewToggle;
        juce::ComboBox sort;
    private:
        ListingPage& page;
    };
    ViewBar viewBar { *this };

    /** Favoris: Liste / Albums / Morceaux and the size of the covers (slider), saved: favouritesView, favouritesCardSize. */
    class FavBar : public juce::Component
    {
    public:
        explicit FavBar (ListingPage& p);
        void resized() override;
        void sync();
        static juce::String mode (AppContext& c);       // "list" | "albums" | "tracks"
        static float cardSize (AppContext& c);          // 110 .. 320 px
        juce::TextButton listButton, albumsButton, tracksButton;
        juce::Slider size;
    private:
        ListingPage& page;
    };
    FavBar favBar { *this };
    bool showFavBar = false;
    IconButton editButton;              // album page: metadata editor (pencil)
    IconButton infoButton;              // album page: detailed metadata (i)
    ArtworkView& getHeroArt() noexcept { return heroArt; }

private:
    std::unique_ptr<juce::Component> captionOwner;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { contentComp.repaint(); }
    struct Header : juce::Component
    {
        ListingPage& page;
        juce::Rectangle<int> artistRect;     // album page: clickable artist name
        explicit Header (ListingPage& p) : page (p) {}
        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent& e) override
        {
            setMouseCursor (artistRect.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (page.hero && page.heroArtist.isNotEmpty() && artistRect.contains (e.getPosition()))
                page.ctx.navigate ({ PageId::ArtistDetail, page.heroArtist });
        }
    };
    Header header { *this };
    ArtworkView heroArt;
    juce::TextButton playAll { "Lire" }, shuffleAll { "Aléatoire"_t }, downloadAll { "Télécharger"_t }, cta;
    std::unique_ptr<PluginSlot> homeSlot;
};

class SourcePage : public ScrollPage
{
public:
    explicit SourcePage (AppContext& c);
    /** id: "local", "upnp"... arg (NAS): server udn, folder id and breadcrumb (see upnpArg()). */
    void setSource (const juce::String& id, const juce::String& arg = {});
    void layoutContent (int width) override;
    void refresh() override { setSource (sourceId, sourceArg); }
    static juce::String upnpArg (const juce::String& udn, const juce::String& objectId, const juce::StringArray& path);

private:
    void buildLocal();
    void buildUpnp();
    void buildGoogleDrive();
    void buildProvider (MediaProvider& p);
    juce::TextEditor* addField (const juce::String& label, const juce::String& key, bool password = false);
    juce::TextButton* addButton (const juce::String& text, std::function<void()> fn);
    void addText (const juce::String& text, bool dim = true);

    juce::String sourceId, sourceArg, heading, description;
    juce::OwnedArray<juce::Component> rows;
    std::vector<int> rowHeights;
    std::unique_ptr<TrackList> tracks;
    std::unique_ptr<AlbumGrid> albums;
    std::map<juce::String, std::vector<UpnpEntry>> upnpCache;   // "udn|objectId" -> children
    juce::StringArray upnpLoading;
    std::map<juce::String, std::vector<DriveItem>> driveCache;  // folder id ("root", "shared", "drives"...) -> children
    juce::StringArray driveLoading;
    bool autoDiscoveryDone = false, autoDiscoveryRunning = false;
};

class SettingsPage : public ScrollPage
{
public:
    explicit SettingsPage (AppContext& c);
    void layoutContent (int width) override;
    void refresh() override;
    /** profil | audio | lecture | immersive | bibliotheque | apropos (the ids before v1.0.0 are redirected: canonicalTab) */
    void setTab (const juce::String& t) { tab = canonicalTab (t); refresh(); viewport.setViewPosition (0, 0); }
    /** interface -> profil, remote -> bibliotheque, outils -> lecture, integrations -> apropos; others unchanged. */
    static juce::String canonicalTab (const juce::String& id);
    /** The tab a section goes to (by its French title, as passed to section()). "*" builds every tab (tests). */
    static juce::String tabOfSection (const juce::String& frenchTitle);
    /** Tests: the labels of the rows built for the current tab (section titles start with "# "). */
    juce::StringArray rowLabels() const;
    juce::String getTab() const { return tab; }
    static juce::StringArray tabIds();
    static juce::StringArray tabLabels();
    bool embedded = false;            // inside the settings window (no page title)

private:
    void section (const juce::String& title);
    bool skipping = false;            // the current section belongs to another tab: its rows are not kept
    void row (const juce::String& label, juce::Component* control, int height = 36, const juce::String& help = {});
    void fullRow (juce::Component* control, int height);   // a component across the whole width (banners)
    juce::String proMark() const;                            // "  ·  PRO" after a Premium setting's label in Aura Free
    juce::OwnedArray<juce::Component> owned;
    struct Row { juce::String label, help; juce::Component* control = nullptr; int height = 36; bool isSection = false, full = false; juce::Component* info = nullptr; };
    /** "+" after the label of the last row: opens explainer (id). */
    void explain (const juce::String& id);
    std::vector<Row> layoutRows;
    struct Labels : juce::Component { SettingsPage& p; explicit Labels (SettingsPage& s) : p (s) { setInterceptsMouseClicks (false, false); } void paint (juce::Graphics&) override; };
    Labels labels { *this };
    std::vector<std::pair<juce::Rectangle<int>, Row>> painted;
    juce::String tab { "audio" };
    void buildAudio();
    void buildLibrary();
    void buildInterface();
    void buildRemote();
    void buildIntegrations();
    void buildTools();
    void buildAbout();
};

} // namespace nx
