// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "MainComponent.h"
#include "Profile.h"
#include "../DSP/StudioTools.h"
#include "../Ext/PluginManager.h"
#include "../Engine/DeviceProfiles.h"
#include "../Library/ArtistInfo.h"
#include "../Remote/RemoteServer.h"
#include "LibraryActions.h"
#include "Dashboard.h"

namespace nx
{

//==============================================================================
void QueuePanel::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    style::paintGlass (g, *this, ctx, getLocalBounds().toFloat(), t.radius(), true);
    auto r = getLocalBounds().reduced (16);
    g.setColour (t.textCol());
    g.setFont (style::font (18.0f, true));
    g.drawText ("File d'attente"_t, r.removeFromTop (30), juce::Justification::centredLeft);
    r.removeFromTop (8);
    const auto& q = ctx.engine().getQueue();
    const int cur = ctx.engine().getCurrentIndex();
    g.saveState();
    g.reduceClipRegion (r);
    int y = r.getY() - (int) scroll;
    for (int i = 0; i < (int) q.size(); ++i)
    {
        auto row = juce::Rectangle<int> (r.getX(), y, r.getWidth(), 44);
        if (i == cur)
        {
            g.setColour (t.accent().withAlpha (0.15f));
            g.fillRoundedRectangle (row.toFloat(), 8.0f);
        }
        auto tr = row.reduced (10, 4);
        g.setColour (i == cur ? t.accent() : t.textCol());
        g.setFont (style::font (13.5f, true));
        g.drawText (q[(size_t) i].title, tr.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (t.textDim());
        g.setFont (style::font (12.0f));
        g.drawText (q[(size_t) i].artist + "  ·  "_t + q[(size_t) i].sourceName, tr, juce::Justification::centredLeft, true);
        y += 46;
    }
    if (q.empty())
    {
        g.setColour (t.textDim());
        g.setFont (style::font (14.0f));
        g.drawText ("Vide"_t, r.removeFromTop (30), juce::Justification::centredLeft);
    }
    g.restoreState();
}

void QueuePanel::mouseUp (const juce::MouseEvent& e)
{
    const int i = (int) ((float) (e.y - 16 - 38) + scroll) / 46;
    if (i >= 0 && i < (int) ctx.engine().getQueue().size()) ctx.engine().playIndex (i);
    repaint();
}

//==============================================================================
void Toast::show (const juce::String& text)
{
    message = text;
    alpha = 1.0f;
    shownAt = juce::Time::getMillisecondCounterHiRes();
    setVisible (true);
    toFront (false);
    repaint();
    startTimerHz (30);
}

void Toast::timerCallback()
{
    const double age = (juce::Time::getMillisecondCounterHiRes() - shownAt) / 1000.0;
    alpha = age < 3.5 ? 1.0f : juce::jmax (0.0f, 1.0f - (float) (age - 3.5) / 0.5f);
    repaint();
    if (alpha <= 0.0f) { stopTimer(); setVisible (false); }
}

void Toast::paint (juce::Graphics& g)
{
    if (message.isEmpty()) return;
    const auto& t = ctx.theme();
    g.setFont (style::font (14.0f, true));
    const float w = juce::jmin ((float) getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), message) + 48.0f);
    auto r = juce::Rectangle<float> (w, (float) getHeight()).withCentre (getLocalBounds().toFloat().getCentre());
    g.setOpacity (alpha);
    g.setColour (t.surface().withAlpha (0.95f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (t.accent().withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
    g.setColour (t.textCol());
    g.drawText (message, r.reduced (16, 0), juce::Justification::centred, true);
}

//==============================================================================
bool AudioStatusChip::isBitPerfect() const
{
    const auto path = ctx.engine().getSignalPath();
    return ! path.nodes.empty() && path.overall == PathQuality::BitPerfect;
}

bool AudioStatusChip::eqOn() const
{
    const auto& s = ctx.studioTools();
    return s.hasHeadphone() ? s.eqActive() : s.peqActive();
}

juce::String AudioStatusChip::eqLabel() const
{
    const auto& s = ctx.studioTools();
    if (const auto* p = s.eqPresetInfo()) return p->chipName();
    if (s.hasHeadphone()) return s.headphone().name.toUpperCase();
    return s.peqActive() ? juce::String ("EQ PARAMÉTRIQUE"_t) : juce::String();
}

int AudioStatusChip::idealWidth() const
{
    const auto f = style::font (12.0f, true);
    return 34 + (int) style::textWidth (f, "Bit-Perfect") + 10 + eqArea().getWidth() + 6;
}

juce::Rectangle<int> AudioStatusChip::eqArea() const
{
    if (eqLabel().isEmpty()) return {};
    const int w = 26 + 22 + (int) std::ceil (style::textWidth (style::font (12.0f, true), eqLabel())) + 8;
    return getLocalBounds().withWidth (juce::jmax (getWidth(), w)).removeFromRight (w).withX (juce::jmax (0, getWidth() - w));
}

void AudioStatusChip::timerCallback()
{
    if (! isShowing()) return;
    const auto key = juce::String ((int) isBitPerfect()) + eqLabel() + juce::String ((int) eqOn());
    if (key == shown) return;
    shown = key;
    if (idealWidth() != getWidth() + 6) if (auto* p = getParentComponent()) p->resized();   // the EQ part appeared / went
    repaint();
}

void AudioStatusChip::paint (juce::Graphics& g)
{
    const auto& t = ctx.theme();
    auto r = getLocalBounds().toFloat();
    g.setColour (style::neutral().withAlpha (isMouseOver (true) ? 0.10f : 0.06f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (t.border());
    g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1.0f);
    auto led = [&] (juce::Rectangle<float> area, bool on, juce::Colour c)
    {
        auto d = juce::Rectangle<float> (8.0f, 8.0f).withCentre (area.getCentre());
        if (on) { g.setColour (c.withAlpha (0.30f)); g.fillEllipse (d.expanded (3.5f)); }
        g.setColour (on ? c : t.textDim().withAlpha (0.45f));
        g.fillEllipse (d);
    };
    const auto f = style::font (12.0f, true);
    g.setFont (f);
    auto left = r.withTrimmedRight ((float) eqArea().getWidth());
    const bool bp = isBitPerfect();
    led (left.removeFromLeft (26.0f).withTrimmedLeft (6.0f), bp, style::qualityColour (t, PathQuality::BitPerfect));
    g.setColour (bp ? t.textCol() : t.textDim());
    g.drawText ("Bit-Perfect", left, juce::Justification::centredLeft, true);
    if (auto eqR = eqArea().toFloat(); ! eqR.isEmpty())
    {
        g.setColour (t.border());
        g.fillRect (eqR.getX(), r.getY() + 6.0f, 1.0f, r.getHeight() - 12.0f);
        const bool on = eqOn();
        style::drawIcon (g, style::Icon::Headphones, eqR.removeFromLeft (26.0f).withSizeKeepingCentre (15.0f, 15.0f).translated (4.0f, 0.0f), on ? t.textCol() : t.textDim());
        led (eqR.removeFromRight (20.0f).withTrimmedRight (6.0f), on, t.accent());
        g.setColour (on ? t.textCol() : t.textDim());
        g.drawText (eqLabel(), eqR, juce::Justification::centredLeft, true);
    }
}

void AudioStatusChip::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked()) return;
    auto& s = ctx.studioTools();
    if (eqArea().contains (e.getPosition()))
    {
        if (s.hasHeadphone()) ctx.setHeadphoneBypass (! s.eqBypass.load());     // bypass / back on, in one click
        else ctx.setParametricEq (s.parametricBands(), ! s.peqActive(), true);
        ctx.showMessage (eqOn() ? "Égaliseur activé : "_t + eqLabel() : "Égaliseur contourné : "_t + eqLabel());
        repaint();
        return;
    }
    ctx.showAuraDsp();
}

//==============================================================================
MainComponent::MainComponent (AppContext& c)
    : background (c), sidebar (c), player (c),
      sidebarButton (style::Icon::SidebarToggle, "Afficher / masquer la barre latérale"_t, c),
      backButton (style::Icon::ChevronLeft, "Précédent"_t, c),
      forwardButton (style::Icon::ChevronRight, "Suivant"_t, c),
      remoteButton (style::Icon::Phone, "Aura Remote : piloter depuis le téléphone (QR code)"_t, c),
      settingsButton (style::Icon::Settings, "Réglages (Cmd/Ctrl + ,)"_t, c),
      streamerButton (style::Icon::Bolt, "Mode Streamer / Gaming : interface au repos (OBS, jeu), audio inchangé"_t, c),
      audioStatus (c), auraDsp (c), artworkViewer (c), detailsSheet (c), studioView (c), tagDoctor (c), lyricsEditor (c), discordCustomizer (c),
      ctx (c), listing (c), nowPlaying (c), sourcePage (c), marketplace (c), queue (c), toast (c),
      settingsWindow (c), immersive (c), onboarding (c)
{
    homeSlot = std::make_unique<PluginSlot> (c, "home.top");
    addAndMakeVisible (background);
    addAndMakeVisible (sidebar);
    addChildComponent (listing);
    addChildComponent (nowPlaying);
    addChildComponent (sourcePage);
    addChildComponent (marketplace);
    for (auto* b : { &sidebarButton, &backButton, &forwardButton, &remoteButton, &settingsButton, &streamerButton }) addAndMakeVisible (b);
    addAndMakeVisible (audioStatus);
    streamerButton.active = perf::streamer();
    streamerButton.onClick = [this] { ctx.setStreamerMode (! ctx.isStreamerMode()); };
    sidebarButton.onClick = [this] { setSidebarVisible (! sidebarVisible); };
    remoteButton.onClick = [this] { showRemote(); };
    settingsButton.onClick = [this] { openSettings ({}); };
    backButton.onClick = [this] { goBack(); };
    sideButtons.go = [this] (bool forward) { if (forward) goForward(); else goBack(); };
    addMouseListener (&sideButtons, true);
    forwardButton.onClick = [this] { goForward(); };
    sidebarVisible = (bool) ctx.settings().get ("sidebarVisible", true);
    sidebarAmount = sidebarVisible ? 1.0f : 0.0f;
    sidebar.setVisible (sidebarVisible);
    sidebarAnim.tick = [this]
    {
        const float target = sidebarVisible ? 1.0f : 0.0f;
        const float step = (1.0f / 60.0f) / 0.2f * ctx.theme().number ("--nx-animation-speed", 1.0f);
        sidebarAmount = sidebarAmount < target ? juce::jmin (target, sidebarAmount + step) : juce::jmax (target, sidebarAmount - step);
        if (sidebarAmount == target) { sidebarAnim.stopTimer(); sidebar.setVisible (sidebarVisible); }
        resized();
    };
    addAndMakeVisible (player);
    addChildComponent (queue);
    addChildComponent (immersive);
    addChildComponent (settingsWindow);
    addChildComponent (auraDsp);
    addChildComponent (artworkViewer);
    addChildComponent (detailsSheet);
    addChildComponent (studioView);
    addChildComponent (tagDoctor);
    addChildComponent (lyricsEditor);
    addChildComponent (discordCustomizer);
    addChildComponent (onboarding);
    addChildComponent (toast);
    settingsWindow.onClose = [this] { grabKeyboardFocus(); };
    immersive.onClose = [this]
    {
        if (auto* peer = getPeer(); peer != nullptr && peer->isFullScreen() && immersiveMadeFullScreen) peer->setFullScreen (false);
        immersiveMadeFullScreen = false;
        player.immersiveButton.active = false;
        player.immersiveButton.repaint();
        grabKeyboardFocus();
    };
    onboarding.onFinished = [this] { sidebar.refresh(); navigate ({ PageId::Home }); grabKeyboardFocus(); };
    setWantsKeyboardFocus (true);
    juce::Desktop::getInstance().addFocusChangeListener (this);

    player.onToggleQueue = [this] { queueVisible = ! queueVisible; queue.setVisible (queueVisible); player.queueButton.active = queueVisible; player.queueButton.repaint(); resized(); };
    player.onToggleLyrics = [this]
    {
        if (current.page != PageId::NowPlaying) { nowPlaying.showLyrics = true; navigate ({ PageId::NowPlaying }); }
        else { nowPlaying.showLyrics = ! nowPlaying.showLyrics; nowPlaying.resized(); }
        player.lyricsButton.active = current.page == PageId::NowPlaying && nowPlaying.showLyrics;
        player.lyricsButton.repaint();
    };
    player.onShowSignalPath = [this] { showSignalPath(); };
    player.onOpenNowPlaying = [this] { navigate ({ PageId::NowPlaying }); };
    player.onImmersive = [this] { setImmersive (! immersive.isVisible()); };

    navigate ({ PageId::Home });
}

MainComponent::~MainComponent() { removeMouseListener (&sideButtons); juce::Desktop::getInstance().removeFocusChangeListener (this); }

void MainComponent::globalFocusChanged (juce::Component* focused)
{
    // A clicked button, slider or list keeps the keyboard focus and would swallow the space bar: hand the focus
    // back to the window so that space = play / pause. Text fields keep it (space types a space there).
    if (focused == nullptr || focused == this || ! isParentOf (focused)) return;
    if (dynamic_cast<juce::TextEditor*> (focused) != nullptr || dynamic_cast<juce::ComboBox*> (focused) != nullptr) return;
    if ((bool) focused->getProperties()["keepsKeyboardFocus"]) return;      // e.g. a shortcut waiting for its new keys
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
}

void MainComponent::showSignalPath()
{
    auto view = std::make_unique<SignalPathView> (ctx, false);
    view->setSize (380, juce::jmax (140, view->getIdealHeight()));
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (view), player.getBounds().withWidth (player.getWidth() * 2 / 3).withX (player.getWidth() / 2), this);
    box.setArrowSize (10.0f);
}

void MainComponent::showRemote()
{
    struct RemotePopup : juce::Component
    {
        AppContext& ctx;
        juce::ToggleButton enable;
        std::unique_ptr<RemotePanel> panel;
        explicit RemotePopup (AppContext& c) : ctx (c), enable ("Activer Aura Remote (Wi-Fi)"_t)
        {
            enable.setToggleState (ctx.remote().isRunning(), juce::dontSendNotification);
            enable.onClick = [this] { ctx.setRemoteEnabled (enable.getToggleState()); enable.setToggleState (ctx.remote().isRunning(), juce::dontSendNotification); update(); };
            addAndMakeVisible (enable);
            update();
        }
        void update()
        {
            if (ctx.remote().isRunning() && panel == nullptr) { panel = std::make_unique<RemotePanel> (ctx); addAndMakeVisible (*panel); }
            if (! ctx.remote().isRunning()) panel.reset();
            setSize (620, ctx.remote().isRunning() ? 48 + RemotePanelHeight : 110);
            resized();
            repaint();
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            enable.setBounds (r.removeFromTop (32));
            if (panel != nullptr) panel->setBounds (r.withTrimmedTop (6));
        }
        void paint (juce::Graphics& g) override
        {
            if (panel != nullptr) return;
            g.setColour (ctx.theme().textDim());
            g.setFont (style::font (13.0f));
            g.drawFittedText ("Contrôlez Aura depuis votre téléphone, sur le même réseau Wi-Fi : activez Aura Remote puis scannez le QR code. "_t
                              "Le serveur ne démarre qu'à la demande."_t, getLocalBounds().reduced (10).withTrimmedTop (40), juce::Justification::topLeft, 3);
        }
    };
    auto popup = std::make_unique<RemotePopup> (ctx);
    juce::CallOutBox::launchAsynchronously (std::move (popup), remoteButton.getBounds(), this);
}

void MainComponent::openSettings (const juce::String& tab)
{
    if (immersive.isVisible()) setImmersive (false);
    settingsWindow.setBounds (getLocalBounds());
    settingsWindow.open (tab);
    if (onboarding.isVisible()) onboarding.toFront (false);
    toast.toFront (false);
}

void MainComponent::showOnboarding()
{
    settingsWindow.close();
    if (immersive.isVisible()) setImmersive (false);
    onboarding.setBounds (getLocalBounds());
    onboarding.start();
    toast.toFront (false);
}

void MainComponent::setImmersive (bool on)
{
    if (on == immersive.isVisible()) return;
    if (on)
    {
        immersive.setBounds (getLocalBounds());
        immersive.open();
        toast.toFront (false);
        if (auto* peer = getPeer(); peer != nullptr && ! peer->isFullScreen() && (bool) ctx.settings().get ("immersiveFullScreen", true))
        {
            peer->setFullScreen (true);
            immersiveMadeFullScreen = true;
        }
        player.immersiveButton.active = true;
        player.immersiveButton.repaint();
    }
    else immersive.close();
}

void MainComponent::languageChanged()
{
    sidebar.refresh();
    player.trackChanged();
    if (settingsWindow.isVisible()) settingsWindow.refresh();
    if (onboarding.isVisible()) { onboarding.setStep (onboarding.getStep()); }
    open (current);
    repaint();
}

void MainComponent::resized()
{
    background.setBounds (getLocalBounds());
    const auto& t = ctx.theme();
    const int margin = 12;
    auto r = getLocalBounds().reduced (margin);

    player.setUiScale (playerScale());
    const int playerH = playerHeight();
    auto position = ctx.layout.getProperty ("playerPosition", t.text ("--nx-player-position", "bottom")).toString();
    if (! (bool) ctx.layout.getProperty ("playerFloating", true))
    {
        // flush with the window edge, full width, no floating card
        auto full = getLocalBounds();
        player.setBounds (position == "top" ? full.removeFromTop (playerH) : full.removeFromBottom (playerH));
        if (position == "top") r.removeFromTop (playerH); else r.removeFromBottom (playerH);
    }
    else player.setBounds (position == "top" ? r.removeFromTop (playerH) : r.removeFromBottom (playerH));
    if (position == "top") r.removeFromTop (margin); else r.removeFromBottom (margin);

    // Sidebar: slides out to the left (animated toggle), the content takes the room.
    const int sideW = (int) ctx.layout.getProperty ("sidebarWidth", t.number ("--nx-sidebar-width", 236.0f));
    const float ease = sidebarAmount * sidebarAmount * (3.0f - 2.0f * sidebarAmount);
    const int shown = juce::roundToInt ((float) (sideW + margin) * ease);
    sidebar.setBounds (r.getX() - (sideW + margin) + shown, r.getY(), sideW, r.getHeight());
    r.removeFromLeft (shown);

    // Navigation row: sidebar toggle, back, forward ... Aura Remote, settings (gear).
    auto nav = r.removeFromTop (34);
    for (auto* b : { &sidebarButton, &backButton, &forwardButton })
    {
        b->setBounds (nav.removeFromLeft (34).reduced (2));
        nav.removeFromLeft (2);
    }
    settingsButton.setBounds (nav.removeFromRight (34).reduced (2));
    nav.removeFromRight (4);
    remoteButton.setBounds (nav.removeFromRight (34).reduced (2));
    streamerButton.setBounds (nav.removeFromRight (34).reduced (2));
    nav.removeFromRight (8);
    audioStatus.setBounds (nav.removeFromRight (juce::jmin (audioStatus.idealWidth(), juce::jmax (0, nav.getWidth() - 20))).reduced (3, 3));
    remoteButton.active = ctx.remote().isRunning();
    r.removeFromTop (2);

    if (queueVisible) queue.setBounds (r.removeFromRight (juce::jmin (340, r.getWidth() / 3)).withTrimmedLeft (0));
    if (queueVisible) r.removeFromRight (margin);

    for (auto* p : std::initializer_list<juce::Component*> { &listing, &nowPlaying, &sourcePage, &marketplace }) p->setBounds (r);
    for (auto* o : std::initializer_list<juce::Component*> { &settingsWindow, &auraDsp, &immersive, &onboarding, &artworkViewer, &detailsSheet, &studioView, &tagDoctor, &lyricsEditor, &discordCustomizer }) o->setBounds (getLocalBounds());
    placeToast();
}

int MainComponent::playerHeight() const
{
    const auto density = ctx.layout.getProperty ("playerDensity", "comfortable").toString();
    const int base = (int) ctx.theme().number ("--nx-player-height", 84.0f);
    const int h = density == "compact" ? juce::jmax (60, base - 18) : base;
    return juce::roundToInt ((float) h * playerScale());
}

float MainComponent::playerScale() const
{
    constexpr float from = 1600.0f, to = 2560.0f, maxScale = 104.0f / 84.0f;
    return 1.0f + juce::jlimit (0.0f, 1.0f, ((float) getWidth() - from) / (to - from)) * (maxScale - 1.0f);
}

void MainComponent::placeToast()
{
    // Immersive view: top-left corner, so the toast never covers the waveform and controls at the bottom.
    if (immersive.isVisible())
    {
        toast.setBounds (juce::Rectangle<int> (24, 18, juce::jmin (520, getWidth() / 2 - 100), 40));
        return;
    }
    const int playerH = playerHeight();
    toast.setBounds (getLocalBounds().withSizeKeepingCentre (juce::jmin (640, getWidth() - 40), 40).withY (getHeight() - playerH - 12 * 2 - 52));
}

void MainComponent::showPage (juce::Component* page)
{
    if (visiblePage == page) { page->setVisible (true); return; }
    if (visiblePage != nullptr) visiblePage->setVisible (false);
    visiblePage = page;
    page->setAlpha (0.0f);
    page->setVisible (true);
    fadeProgress = 0.0f;
    if (perf::streamer()) { page->setAlpha (1.0f); fadeProgress = 1.0f; return; }   // no transition in Streamer mode
    startTimerHz (60);
}

void MainComponent::setSidebarVisible (bool visible, bool animate)
{
    sidebarVisible = visible;
    ctx.settings().set ("sidebarVisible", visible);
    sidebarButton.active = false;
    if (visible) sidebar.setVisible (true);
    if (animate && isShowing() && ! perf::streamer()) sidebarAnim.startTimerHz (60);
    else { sidebarAmount = visible ? 1.0f : 0.0f; sidebar.setVisible (visible); resized(); }
}

bool MainComponent::isLocalPage (PageId p) noexcept
{
    return p == PageId::Library || p == PageId::Albums || p == PageId::Artists || p == PageId::Songs || p == PageId::RecentlyAdded
        || p == PageId::Genre || p == PageId::AlbumDetail || p == PageId::ArtistDetail;
}

void MainComponent::rememberLocalView()
{
    if (visiblePage == &listing) scrollMemory[viewKey (current)] = listing.getScrollY();   // exact Viewport position of the page being left
    if (visiblePage == &listing && isLocalPage (current.page)) { localView = current; localScroll = listing.getScrollY(); }
}

void MainComponent::navigate (const PageRequest& request)
{
    auto r = request;
    if (r.page == PageId::Settings) { openSettings (r.a); return; }   // a window over the page, not a page
    if (r.page == PageId::Library && r.b == "sidebar")
    {
        // "Local" in the sidebar: coming from another section, back to the album / artist that was open (same scroll);
        // already inside Local (an album, an artist...), a click goes back to the root: the grid of all the albums.
        r.b = {};
        rememberLocalView();
        if (isLocalPage (current.page))
        {
            localView = r;
            restoreScroll = true;                 // the grid comes back where it was left
        }
        else if (localView.page == PageId::AlbumDetail || localView.page == PageId::ArtistDetail
            || (localView.page == PageId::Genre && localView.a.isNotEmpty()))
        {
            r = localView;
            pendingScroll = localScroll;
        }
    }
    if (settingsWindow.isVisible()) settingsWindow.close();
    // History: drop the "forward" part, collapse consecutive searches (typing) into one entry.
    if (historyPos >= 0 && history[(size_t) historyPos] == r) { open (r); return; }
    history.resize ((size_t) (historyPos + 1));
    if (! history.empty() && history.back().page == PageId::Search && r.page == PageId::Search) history.back() = r;
    else history.push_back (r);
    if (history.size() > 200) history.erase (history.begin());
    historyPos = (int) history.size() - 1;
    open (r);
}

void MainComponent::goBack()
{
    if (! canGoBack()) return;
    restoreScroll = true;
    open (history[(size_t) --historyPos]);
}

void MainComponent::goForward()
{
    if (! canGoForward()) return;
    restoreScroll = true;
    open (history[(size_t) ++historyPos]);
}

void MainComponent::updateNavButtons()
{
    backButton.setEnabled (canGoBack());
    forwardButton.setEnabled (canGoForward());
    // the tooltip names the current (reassignable) shortcut
    backButton.setTooltip ("Page précédente"_t + " (" + shortcuts::describe (shortcuts::get (ctx.settings(), shortcuts::Action::PageBack)) + ")");
    forwardButton.setTooltip ("Page suivante"_t + " (" + shortcuts::describe (shortcuts::get (ctx.settings(), shortcuts::Action::PageForward)) + ")");
}

void MainComponent::open (const PageRequest& r)
{
    rememberLocalView();                       // scroll position of the page being left
    int scroll = pendingScroll;
    pendingScroll = -1;
    if (scroll < 0 && restoreScroll) scroll = rememberedScroll (r);
    restoreScroll = false;
    if (isLocalPage (r.page)) { localView = r; localScroll = 0; }
    current = r;
    updateNavButtons();
    sidebar.setActive (r);
    player.lyricsButton.active = r.page == PageId::NowPlaying && nowPlaying.showLyrics;
    player.lyricsButton.repaint();

    if (r.page == PageId::NowPlaying) { nowPlaying.trackChanged(); showPage (&nowPlaying); return; }
    if (r.page == PageId::Source) { sourcePage.setSource (r.a, r.b); showPage (&sourcePage); return; }
    if (r.page == PageId::Marketplace || r.page == PageId::UserPlugins)
    {
        marketplace.setMode (r.page == PageId::UserPlugins ? MarketplacePage::Mode::UserPlugins : MarketplacePage::Mode::Gallery, r.a);
        showPage (&marketplace);
        return;
    }

    auto& lib = ctx.library();
    listing.hero = false;
    listing.heroArtwork = {};
    listing.heroArtist = {};
    listing.heroGroup = {};
    listing.heroTracks.clear();
    listing.collection = {};
    listing.showViewBar = false;
    listing.showFavBar = false;
    listing.topSlot = nullptr;
    listing.ctaText = {};
    listing.ctaAction = nullptr;
    listing.grid.maxRows = 0;
    listing.grid.roundArt = false;
    listing.grid.libraryAlbums = true;
    listing.grid.onContextMenu = nullptr;
    listing.showPills = false;
    listing.showSourcePills = false;
    listing.artistName = {};
    listing.list.playlistContext = 0;
    listing.list.onChanged = nullptr;
    listing.list.onEdit = nullptr;
    listing.grid.onOpen = [this] (const AlbumInfo& a) { navigate ({ PageId::AlbumDetail, a.artist, a.title, a.group }); };
    listing.grid.onPlay = [this] (const AlbumInfo& a) { ctx.playTracks (ctx.library().getAlbumTracks (a.artist, a.title, a.group), 0); };
    if (homeSlot->getParentComponent() != nullptr) homeSlot->getParentComponent()->removeChildComponent (homeSlot.get());

    switch (r.page)
    {
        case PageId::Home:
            listing.loader = [this, &lib] (ListingPage& p)
            {
                const int hour = juce::Time::getCurrentTime().getHours();
                p.title = profile::greeting (hour, profile::name (ctx), i18n::isEnglish());   // too long: drawPageTitle ends it with "…"
                const int n = lib.countTracks();
                p.subtitle = n == 0 ? juce::String ("Ajoutez un dossier de musique ou connectez une source dans la barre latérale."_t)
                                    : juce::String (n) + " morceaux · "_t + juce::String ((int) lib.getAlbums ("added", 100000).size()) + " albums";
                homeSlot->refreshPlugins();
                p.topSlot = n > 0 ? homeSlot.get() : nullptr;
                p.ctaText = n == 0 ? juce::String ("Ajouter un dossier de musique"_t) : juce::String();
                p.ctaAction = [this] { navigate ({ PageId::Source, "local" }); };
                p.grid.maxRows = 2;
                p.showViewBar = n > 0;
                p.grid.setAlbums (lib.getAlbums ("added", 48));
                p.list.setTracks (lib.getRecentlyAdded (12));
                p.heroTracks = p.list.getTracks();
                if (n > 0) p.collection = "local";            // Lire / Aléatoire: the whole library, not the 12 recent tracks
            };
            break;
        case PageId::Library:
        case PageId::RecentlyAdded:
        case PageId::Albums:
        case PageId::Artists:
        case PageId::Songs:
        case PageId::Genre:
        {
            // One library view with the Audirvana-style pills: views, then quality filters.
            juce::String tab = r.page == PageId::RecentlyAdded ? "recents" : r.page == PageId::Albums ? "albums" : r.page == PageId::Artists ? "artistes"
                             : r.page == PageId::Songs ? "pistes" : r.page == PageId::Genre ? "genres" : (r.a.isNotEmpty() ? r.a : juce::String ("albums"));
            listing.loader = [this, &lib, tab, r] (ListingPage& p)
            {
                p.showPills = true;
                p.showViewBar = tab != "artistes" && tab != "pistes" && ! (tab == "genres" && r.page != PageId::Genre);
                p.pills.setPills ({ "albums", "artistes", "pistes", "genres", "recents", "dxd", "dsd", "hires", "cd" },
                                  { "Albums", "Artistes"_t, "Pistes"_t, "Genres", "Ajouts récents"_t, "DXD", "DSD", "Hi-Res", "CD" }, tab);
                p.pills.setCounts ({ { "dxd", lib.countTracksFiltered (QualityFilter::Dxd) }, { "dsd", lib.countTracksFiltered (QualityFilter::Dsd) },
                                     { "hires", lib.countTracksFiltered (QualityFilter::HiRes) }, { "cd", lib.countTracksFiltered (QualityFilter::Cd) } });
                p.list.setTracks ({});
                p.grid.setAlbums ({});
                p.title = "Bibliothèque"_t;
                // where the music lives: all, the local folders, the NAS, Google Drive (only when one of them is used)
                const int nNas = lib.countTracks ("upnp"), nDrive = lib.countTracks ("gdrive");
                const auto src = r.b == "local" || r.b == "upnp" || r.b == "gdrive" ? r.b : juce::String();
                p.showSourcePills = (nNas > 0 || nDrive > 0) && r.page != PageId::Genre;
                juce::StringArray srcIds { "tout", "local" }, srcLabels { "Toutes les sources"_t, "Local"_t };
                if (nNas > 0) { srcIds.add ("upnp"); srcLabels.add ("NAS"); }
                if (nDrive > 0) { srcIds.add ("gdrive"); srcLabels.add ("Google Drive"); }
                p.sourcePills.setPills (srcIds, srcLabels, src.isEmpty() ? juce::String ("tout") : src);
                p.sourcePills.setCounts ({ { "local", lib.countTracks ("local") }, { "upnp", nNas }, { "gdrive", nDrive } });
                const auto filter = p.showSourcePills || r.page == PageId::Genre ? src : juce::String();
                const auto srcName = filter == "local" ? " · local"_t : filter == "upnp" ? juce::String (" · NAS") : filter == "gdrive" ? juce::String (" · Google Drive") : juce::String();
                if (tab == "albums")
                {
                    auto albums = lib.getAlbums ("artist", 5000, filter);
                    p.subtitle = juce::String ((int) albums.size()) + " albums" + srcName;
                    p.grid.setAlbums (albums);
                }
                else if (tab == "recents")
                {
                    p.subtitle = "Ajouts récents"_t + srcName;
                    p.grid.setAlbums (lib.getAlbums ("added", 500, filter));
                }
                else if (tab == "artistes")
                {
                    std::vector<AlbumInfo> cards;
                    juce::StringArray names;
                    for (auto& a : lib.getArtists (5000, filter))
                    {
                        AlbumInfo c; c.title = a.name; c.artist = juce::String (a.albumCount) + " albums · "_t + juce::String (a.trackCount) + " morceaux"_t;
                        c.artworkKey = a.artworkKey;
                        if (auto m = lib.getArtistMeta (a.name); m && m->imageUrl.isNotEmpty()) c.artworkKey = m->imageUrl;
                        cards.push_back (c);
                        names.add (a.name);
                    }
                    ctx.artistInfo().prefetch (names);     // photos arrive in the background (≈ 1 artist / s)
                    p.subtitle = juce::String ((int) cards.size()) + " artistes"_t + srcName;
                    p.grid.roundArt = true;
                    p.grid.libraryAlbums = false;
                    p.grid.setAlbums (cards);
                    p.grid.onOpen = [this] (const AlbumInfo& a) { navigate ({ PageId::ArtistDetail, a.title }); };
                    p.grid.onPlay = [this] (const AlbumInfo& a) { ctx.playTracks (ctx.library().getArtistTracks (a.title), 0); };
                }
                else if (tab == "pistes")
                {
                    auto tracks = lib.getTracks ("artist", 20000, filter);
                    p.subtitle = juce::String ((int) tracks.size()) + " morceaux"_t + srcName;
                    p.list.setTracks (tracks);
                    p.heroTracks = tracks;
                }
                else if (tab == "genres")
                {
                    if (r.page == PageId::Genre && r.a.isNotEmpty())
                    {
                        p.title = r.a;
                        p.subtitle = "Genre"_t;
                        p.subtitle = "Genre"_t + srcName;
                        p.grid.setAlbums (lib.getAlbumsFiltered (QualityFilter::Any, r.a, "artist", 5000, filter));
                        p.heroTracks = lib.getTracksFiltered (QualityFilter::Any, r.a, 20000, filter);
                    }
                    else
                    {
                        std::vector<AlbumInfo> cards;
                        for (auto& gnr : lib.getGenres (filter))
                        {
                            AlbumInfo c; c.title = gnr.name; c.artist = juce::String (gnr.albumCount) + " albums · "_t + juce::String (gnr.trackCount) + " morceaux"_t;
                            c.artworkKey = gnr.artworkKey;
                            cards.push_back (c);
                        }
                        p.subtitle = cards.empty() ? juce::String ("Aucun genre dans les tags"_t) : juce::String ((int) cards.size()) + " genres" + srcName;
                        p.grid.libraryAlbums = false;
                        p.grid.setAlbums (cards);
                        p.grid.onOpen = [this, filter] (const AlbumInfo& a) { navigate ({ PageId::Genre, a.title, filter }); };
                        p.grid.onPlay = [this, filter] (const AlbumInfo& a) { ctx.playTracks (ctx.library().getTracksFiltered (QualityFilter::Any, a.title, 20000, filter), 0); };
                    }
                }
                else
                {
                    const auto q = tab == "dxd" ? QualityFilter::Dxd : tab == "dsd" ? QualityFilter::Dsd : tab == "hires" ? QualityFilter::HiRes : QualityFilter::Cd;
                    const juce::String names[] = { {}, "DXD (352,8 / 384 kHz)"_t, "DSD (natif, DoP ou converti)"_t, "Hi-Res (> 48 kHz ou > 16 bits)"_t, "Qualité CD (16 bits / 44,1 – 48 kHz)"_t };
                    auto albums = lib.getAlbumsFiltered (q, {}, "artist", 5000, filter);
                    p.subtitle = juce::String ((int) albums.size()) + " albums · "_t + names[(int) q] + srcName;
                    p.grid.setAlbums (albums);
                    p.heroTracks = lib.getTracksFiltered (q, {}, 20000, filter);
                }
                if (p.heroTracks.empty() && lib.countTracks() > 0) p.collection = "local";   // views without a track list: play the library
            };
            break;
        }
        case PageId::AlbumDetail:
            listing.loader = [this, &lib, r] (ListingPage& p)
            {
                auto tracks = lib.getAlbumTracks (r.a, r.b, r.c);
                p.heroGroup = r.c;
                p.hero = true;
                p.title = r.b;
                double dur = 0; int year = 0; juce::String badge, art, nas;
                for (auto& t : tracks) { dur += t.duration; year = juce::jmax (year, t.year); if (art.isEmpty()) art = t.artworkKey; if (t.source.startsWith ("upnp") || t.source == "gdrive") nas = t.source; }
                if (! tracks.empty()) badge = tracks.front().resolutionBadge();
                p.heroArtwork = art;
                p.heroArtist = r.a;
                p.subtitle = r.a + "\n" + (year > 0 ? juce::String (year) + " · "_t : juce::String()) + juce::String ((int) tracks.size()) + " morceaux · "_t
                             + style::formatTime (dur) + (badge.isNotEmpty() ? " · "_t + badge : juce::String())
                             + (nas.isNotEmpty() ? " · "_t + ctx.networkSourceLabel (nas) : juce::String());
                p.grid.setAlbums ({});
                p.list.setTracks (tracks, false, false, true);
                p.list.onEdit = [this] (const TrackInfo& t) { actions::editTrack (ctx, t); };
                p.heroTracks = tracks;
            };
            break;
        case PageId::Favourites:
            listing.loader = [this, &lib] (ListingPage& p)
            {
                auto albums = lib.getFavouriteAlbums();
                auto tracks = lib.getFavouriteTracks();
                p.title = "Favoris"_t;
                p.subtitle = albums.empty() && tracks.empty() ? juce::String ("Cliquez sur le cœur d'un morceau, ou clic droit › Ajouter aux favoris, ou glissez des morceaux sur Favoris."_t)
                                                              : juce::String ((int) albums.size()) + " album(s) · "_t + juce::String ((int) tracks.size()) + " morceau(x)"_t;
                p.showFavBar = ! albums.empty() || ! tracks.empty();
                const auto mode = ListingPage::FavBar::mode (ctx);
                if (mode == "albums")
                {
                    // the favourite albums, then the albums of the favourite tracks (one card each)
                    for (auto& t : tracks)
                    {
                        const auto artist = t.albumArtist.isNotEmpty() ? t.albumArtist : t.artist;
                        auto it = std::find_if (albums.begin(), albums.end(), [&] (const AlbumInfo& a) { return a.title == t.album && a.artist == artist; });
                        if (it == albums.end())
                        {
                            AlbumInfo a;
                            a.title = t.album.isNotEmpty() ? t.album : t.title;
                            a.artist = artist;
                            a.artworkKey = t.artworkKey;
                            a.year = t.year;
                            albums.push_back (a);
                            it = albums.end() - 1;
                        }
                        it->maxRate = juce::jmax (it->maxRate, t.sampleRate);
                        it->maxBits = juce::jmax (it->maxBits, t.bitsPerSample);
                        it->hasDsd = it->hasDsd || t.isDsd;
                        it->lossy = it->lossy || t.lossy;
                        if (it->artworkKey.isEmpty()) it->artworkKey = t.artworkKey;
                    }
                    p.grid.setAlbums (albums);
                    p.list.setTracks ({});
                }
                else if (mode == "tracks")
                {
                    // one card per track: a click plays the favourites from it
                    std::vector<AlbumInfo> cards;
                    for (auto& t : tracks)
                    {
                        AlbumInfo a;
                        a.title = t.title;
                        a.artist = t.displayArtist();
                        a.artworkKey = t.artworkKey;
                        a.year = t.year;
                        a.maxRate = t.sampleRate;
                        a.maxBits = t.bitsPerSample;
                        a.hasDsd = t.isDsd;
                        a.lossy = t.lossy;
                        a.source = juce::String (t.id);
                        cards.push_back (a);
                    }
                    p.grid.libraryAlbums = false;
                    auto playFrom = [this, tracks] (const AlbumInfo& a)
                    {
                        for (size_t i = 0; i < tracks.size(); ++i)
                            if (juce::String (tracks[i].id) == a.source) { ctx.playTracks (tracks, (int) i); return; }
                    };
                    p.grid.onOpen = playFrom;
                    p.grid.onPlay = playFrom;
                    p.grid.setAlbums (cards);
                    p.list.setTracks ({});
                }
                else
                {
                    p.grid.setAlbums (albums);
                    p.list.setTracks (tracks);
                }
                p.heroTracks = tracks;
                if (! tracks.empty()) p.collection = "favourites";
                p.list.onChanged = [this] { refreshCurrentPage(); };
            };
            break;
        case PageId::ArtistDetail:
            listing.loader = [&lib, r] (ListingPage& p)
            {
                std::vector<AlbumInfo> albums;
                for (auto& a : lib.getAlbums ("year", 5000)) if (a.artist == r.a) albums.push_back (a);
                const auto tracks = lib.getArtistTracks (r.a);
                p.artistName = r.a;
                p.title = r.a; p.subtitle = {};
                p.artistHeader.setArtist (r.a, (int) albums.size(), (int) tracks.size());
                p.grid.setAlbums (albums);
                p.list.setTracks (tracks);
                p.heroTracks = tracks;
            };
            break;
        case PageId::Playlists:
            listing.loader = [this, &lib] (ListingPage& p)
            {
                std::vector<AlbumInfo> cards;
                for (auto& pl : lib.getPlaylists())
                {
                    AlbumInfo c; c.title = pl.name; c.artist = juce::String (pl.trackCount) + " morceaux · "_t + pl.source; c.source = juce::String (pl.id);
                    auto tracks = lib.getPlaylistTracks (pl.id);
                    if (! tracks.empty()) c.artworkKey = tracks.front().artworkKey;
                    cards.push_back (c);
                }
                p.title = "Playlists"; p.subtitle = cards.empty() ? juce::String ("Importez vos playlists depuis une source, ou créez-en une."_t) : juce::String();
                p.ctaText = "Importer une playlist…"_t;
                p.ctaAction = [this] { actions::importPlaylistFile (ctx); };
                p.grid.setAlbums (cards);
                p.grid.onOpen = [this] (const AlbumInfo& a) { navigate ({ PageId::PlaylistDetail, a.source }); };
                p.grid.onPlay = [this] (const AlbumInfo& a) { ctx.playTracks (ctx.library().getPlaylistTracks (a.source.getLargeIntValue()), 0); };
                p.list.setTracks ({});
            };
            break;
        case PageId::PlaylistDetail:
            listing.loader = [this, &lib, r] (ListingPage& p)
            {
                const auto id = r.a.getLargeIntValue();
                juce::String name;
                for (auto& pl : lib.getPlaylists()) if (pl.id == id) name = pl.name;
                auto tracks = lib.getPlaylistTracks (id);
                p.title = name; p.subtitle = juce::String ((int) tracks.size()) + " morceaux"_t;
                p.grid.setAlbums ({});
                p.list.setTracks (tracks);
                p.list.playlistContext = id;
                p.heroTracks = tracks;
                p.ctaText = "Exporter la playlist…"_t;
                p.ctaAction = [this, &p, id] { actions::exportPlaylistMenu (ctx, id, &p); };
            };
            break;
        case PageId::Search:
            listing.loader = [this, &lib, r] (ListingPage& p)
            {
                p.title = "Recherche"; p.subtitle = "« "_t + r.a + " »"_t + "  ·  bibliothèque + sources connectées"_t;
                // matching artists first: round cards that open the artist page
                {
                    std::vector<AlbumInfo> cards;
                    juce::StringArray names;
                    for (auto& a : lib.getArtists())
                        if (a.name.containsIgnoreCase (r.a) && cards.size() < 12)
                        {
                            AlbumInfo c; c.title = a.name; c.artist = juce::String (a.albumCount) + " albums"_t;
                            c.artworkKey = a.artworkKey;
                            if (auto m = lib.getArtistMeta (a.name); m && m->imageUrl.isNotEmpty()) c.artworkKey = m->imageUrl;
                            cards.push_back (c);
                            names.add (a.name);
                        }
                    ctx.artistInfo().prefetch (names);
                    p.grid.roundArt = ! cards.empty();
                    p.grid.libraryAlbums = cards.empty();
                    p.grid.setAlbums (cards);
                    if (! cards.empty())
                    {
                        p.grid.onOpen = [this] (const AlbumInfo& a) { navigate ({ PageId::ArtistDetail, a.title }); };
                        p.grid.onPlay = [this] (const AlbumInfo& a) { ctx.playTracks (ctx.library().getArtistTracks (a.title), 0); };
                    }
                }
                p.list.setTracks (lib.search (r.a, 200));
                p.heroTracks = p.list.getTracks();
                juce::Component::SafePointer<MainComponent> safe (this);
                const auto query = r.a;
                ctx.providers().search (query, [safe, query] (std::vector<TrackInfo> results)
                {
                    if (safe == nullptr || safe->current.page != PageId::Search || safe->current.a != query) return;
                    safe->listing.list.setTracks (results);
                    safe->listing.heroTracks = results;
                    safe->listing.layoutContent (safe->listing.getWidth() - 10);
                });
            };
            break;
        default: break;
    }
    listing.refresh();
    listing.scrollToTop();
    showPage (&listing);
    listing.scrollToTop();
    if (scroll > 0) listing.setScrollY (scroll);
}

void MainComponent::refreshCurrentPage()
{
    if (visiblePage == &listing) listing.refresh();
    else if (visiblePage == &sourcePage) sourcePage.refresh();
    else if (visiblePage == &marketplace) marketplace.refresh();
    sidebar.refresh();
}

void MainComponent::trackChanged()
{
    player.trackChanged();
    if (immersive.isVisible()) immersive.trackChanged();
    nowPlaying.trackChanged();
    queue.repaint();
    if (const auto* t = ctx.currentTrack()) background.setArtwork (t->artworkKey, t->album);
    listing.list.repaint();
}

void MainComponent::stateChanged()
{
    player.stateChanged();
    queue.repaint();
}

void MainComponent::themeChanged()
{
    background.themeChanged();
    resized();
    for (auto* p : std::initializer_list<juce::Component*> { &listing, &sourcePage }) p->resized();
    rebuildPagesLater();
    repaint();
}

void MainComponent::rebuildPagesLater()
{
    // Async: the change usually comes from a control on one of these pages (theme switch, theme combo, accent dot);
    // rebuilding them now would delete that control inside its own callback (use after free, the theme crash).
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe == nullptr) return;
        if (safe->settingsWindow.isVisible()) safe->settingsWindow.refresh();
        if (safe->immersive.isVisible()) safe->immersive.refreshConfig();
        if (safe->current.page == PageId::Marketplace || safe->current.page == PageId::UserPlugins) safe->marketplace.refresh();
    });
}

void MainComponent::pluginsChanged()
{
    player.refreshPlugins();
    sidebar.refreshPlugins();
    nowPlaying.refreshPlugins();
    homeSlot->refreshPlugins();
    if (current.page == PageId::Home) listing.refresh();
    rebuildPagesLater();
}

void MainComponent::timerCallback()
{
    // page cross-fade (180 ms at animation speed 1)
    fadeProgress = juce::jmin (1.0f, fadeProgress + (1.0f / 60.0f) / 0.18f * ctx.theme().number ("--nx-animation-speed", 1.0f));
    if (visiblePage != nullptr) visiblePage->setAlpha (1.0f - (1.0f - fadeProgress) * (1.0f - fadeProgress));
    if (fadeProgress >= 1.0f) stopTimer();
}

void MainComponent::performShortcut (shortcuts::Action a)
{
    using A = shortcuts::Action;
    auto& e = ctx.engine();
    switch (a)
    {
        case A::PlayPause:  e.togglePlayPause(); break;
        case A::Next:       e.next(); break;
        case A::Previous:   e.previous(); break;
        case A::VolumeUp:   player.stepVolume (0.05); break;
        case A::VolumeDown: player.stepVolume (-0.05); break;
        case A::Mute:       ctx.toggleMute(); break;
        case A::Shuffle:    player.shuffleButton.onClick(); break;
        case A::Repeat:     player.repeatButton.onClick(); break;
        case A::Streamer:   ctx.setStreamerMode (! ctx.isStreamerMode()); break;
        case A::Search:     if (! sidebarVisible) setSidebarVisible (true, false); sidebar.getSearchField().grabKeyboardFocus(); break;
        case A::PageBack:   goBack(); break;
        case A::PageForward: goForward(); break;
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    auto& e = ctx.engine();
    if (k == juce::KeyPress::escapeKey)
    {
        if (artworkViewer.isVisible()) artworkViewer.close();
        else if (detailsSheet.isVisible()) detailsSheet.close();
        else if (studioView.isVisible()) studioView.close();
        else if (tagDoctor.isVisible()) tagDoctor.close();
        else if (lyricsEditor.isVisible()) lyricsEditor.close();
        else if (discordCustomizer.isVisible()) discordCustomizer.close();
        else if (auraDsp.isVisible()) auraDsp.close();
        else if (settingsWindow.isVisible()) settingsWindow.close();
        else if (immersive.isVisible()) setImmersive (false);
        grabKeyboardFocus();                                         // leave the search field
        return true;
    }
    if (k == juce::KeyPress (',', juce::ModifierKeys::commandModifier, 0)) { openSettings ({}); return true; }
    if (onboarding.isVisible()) return false;
    // reassignable shortcuts first (Réglages › Interface › Raccourcis clavier)
    if (const auto action = shortcuts::match (ctx.settings(), k)) { performShortcut (*action); return true; }
    if (k == juce::KeyPress::rightKey) { e.seek (e.getPositionSeconds() + 10.0); return true; }
    if (k == juce::KeyPress::leftKey)  { e.seek (juce::jmax (0.0, e.getPositionSeconds() - 10.0)); return true; }
    if (k == juce::KeyPress ('l', juce::ModifierKeys::commandModifier, 0)) { if (player.onToggleLyrics) player.onToggleLyrics(); return true; }
    if (k == juce::KeyPress ('m', juce::ModifierKeys::commandModifier, 0)) { ctx.toggleMiniPlayer(); return true; }
    // Navigation history (Page précédente / suivante are reassignable above; these stay as fixed extras) and sidebar
    if (k == juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0)) { goBack(); return true; }
    if (k == juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0)) { goForward(); return true; }
    if (k == juce::KeyPress ('b', juce::ModifierKeys::commandModifier, 0)) { setSidebarVisible (! sidebarVisible); return true; }
    if (k == juce::KeyPress::backspaceKey && dynamic_cast<juce::TextEditor*> (getCurrentlyFocusedComponent()) == nullptr) { goBack(); return true; }
    // A-B loop: I = start, O = end + loop, L = off
    if (k.getModifiers().isAnyModifierKeyDown() == false)
    {
        const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
        if (c == 'i') { ctx.markLoopA(); return true; }
        if (c == 'o') { ctx.markLoopB(); return true; }
        if (c == 'l') { ctx.clearLoop(); return true; }
        if (c == 'f') { setImmersive (! immersive.isVisible()); return true; }
    }
    return false;
}

} // namespace nx
