// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "LibraryActions.h"
#include "../Library/PlaylistFiles.h"
#include "../Providers/MediaProvider.h"
#include "../Providers/UpnpProvider.h"
#include "../Providers/GoogleDriveProvider.h"

namespace nx::actions
{

std::vector<juce::int64> trackIds (const std::vector<TrackInfo>& tracks)
{
    std::vector<juce::int64> ids;
    for (auto& t : tracks) if (t.id > 0) ids.push_back (t.id);
    return ids;
}

std::vector<TrackInfo> albumTracks (AppContext& ctx, const std::vector<AlbumInfo>& albums)
{
    std::vector<TrackInfo> out;
    for (auto& a : albums)
        for (auto& t : ctx.library().getAlbumTracks (a.artist, a.title, a.group)) out.push_back (t);
    return out;
}

int addToPlaylist (AppContext& ctx, juce::int64 playlistId, const std::vector<juce::int64>& ids)
{
    const int n = ctx.library().appendToPlaylist (playlistId, ids);
    juce::String name;
    for (auto& pl : ctx.library().getPlaylists()) if (pl.id == playlistId) name = pl.name;
    ctx.showMessage (juce::String (n) + " morceau(x) ajouté(s) à « "_t + name + " »"_t);
    ctx.library().notifyChanged();
    return n;
}

juce::int64 createPlaylistWith (AppContext& ctx, const juce::String& name, const std::vector<juce::int64>& ids)
{
    const auto clean = name.trim().isNotEmpty() ? name.trim() : juce::String ("Nouvelle playlist"_t);
    const auto id = ctx.library().createPlaylist (clean, "local");
    ctx.library().appendToPlaylist (id, ids);
    ctx.library().notifyChanged();
    ctx.showMessage ("Playlist « "_t + clean + " » créée ("_t + juce::String ((int) ids.size()) + " morceaux)");
    return id;
}

void promptNewPlaylist (AppContext& ctx, std::vector<juce::int64> ids)
{
    auto* w = new juce::AlertWindow ("Nouvelle playlist"_t, juce::String ((int) ids.size()) + " morceau(x) à ajouter"_t, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", "Ma playlist"_t, "Nom"_t);
    w->addButton ("Créer"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto* app = &ctx;
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, app, ids] (int result)
    {
        if (result == 1) createPlaylistWith (*app, w->getTextEditorContents ("name"), ids);
    }), true);
}

void editAlbum (AppContext& ctx, const AlbumInfo& album)
{
    if (! ctx.isPremium()) { ctx.showUpsell (UpsellReason::MetadataEditor); return; }   // a Premium feature
    auto* w = new juce::AlertWindow ("Modifier l'album"_t, "Les fichiers audio ne sont pas modifiés : seule la bibliothèque est mise à jour."_t, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("album", album.title, "Album"_t);
    w->addTextEditor ("artist", album.artist, "Artiste"_t);
    w->addTextEditor ("year", album.year > 0 ? juce::String (album.year) : juce::String(), "Année"_t);
    // cover: a button that opens a file chooser; the chosen file is shown on the button
    auto cover = std::make_shared<juce::File>();
    auto* pick = new juce::TextButton ("Choisir une pochette…"_t);
    pick->setSize (320, 28);
    juce::Component::SafePointer<juce::TextButton> safePick (pick);
    pick->onClick = [cover, safePick]
    {
        auto chooser = std::make_shared<juce::FileChooser> ("Pochette"_t, juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.jpg;*.jpeg;*.png;*.webp");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [chooser, cover, safePick] (const juce::FileChooser& fc)
        {
            if (! fc.getResult().existsAsFile()) return;
            *cover = fc.getResult();
            if (safePick != nullptr) safePick->setButtonText (cover->getFileName());
        });
    };
    w->addCustomComponent (pick);
    w->addButton ("Enregistrer"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto* app = &ctx;
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, app, album, cover] (int result)
    {
        if (result != 1) return;
        const auto name = w->getTextEditorContents ("album").trim();
        if (name.isEmpty()) { app->showMessage ("Le nom de l'album ne peut pas être vide"_t); return; }
        const auto year = w->getTextEditorContents ("year").getIntValue();
        const int n = app->library().updateAlbum (album.artist, album.title, name, w->getTextEditorContents ("artist"), year, *cover);
        app->library().notifyChanged();
        app->showMessage (n > 0 ? "Album mis à jour ("_t + juce::String (n) + " morceaux)"_t : juce::String ("Aucun morceau modifié"_t));
        const auto newArtist = w->getTextEditorContents ("artist").trim();
        if (n > 0 && (name != album.title || newArtist != album.artist))
            app->navigate ({ PageId::AlbumDetail, newArtist.isNotEmpty() ? newArtist : album.artist, name });
    }), true);
}

void editTrack (AppContext& ctx, const TrackInfo& track)
{
    if (! ctx.isPremium()) { ctx.showUpsell (UpsellReason::MetadataEditor); return; }
    auto* w = new juce::AlertWindow ("Modifier le morceau"_t, "Les fichiers audio ne sont pas modifiés : seule la bibliothèque est mise à jour."_t, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("title", track.title, "Titre"_t);
    w->addTextEditor ("artist", track.artist, "Artiste"_t);
    w->addTextEditor ("no", track.trackNumber > 0 ? juce::String (track.trackNumber) : juce::String(), "N° de piste"_t);
    w->addButton ("Enregistrer"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Annuler"_t, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto* app = &ctx;
    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, app, id = track.id] (int result)
    {
        if (result != 1) return;
        const int n = app->library().updateTrack (id, w->getTextEditorContents ("title"), w->getTextEditorContents ("artist"),
                                                  w->getTextEditorContents ("no").getIntValue());
        if (n == 0) { app->showMessage ("Le titre ne peut pas être vide"_t); return; }
        app->library().notifyChanged();
        app->showMessage ("Morceau mis à jour"_t);
    }), true);
}

juce::PopupMenu playlistSubmenu (AppContext& ctx, std::vector<juce::int64> ids)
{
    juce::PopupMenu m;
    auto* app = &ctx;
    m.addItem ("Nouvelle playlist…"_t, ! ids.empty(), false, [app, ids] { promptNewPlaylist (*app, ids); });
    const auto lists = ctx.library().getPlaylists();
    if (! lists.empty()) m.addSeparator();
    for (auto& pl : lists)
        m.addItem (pl.name + "  (" + juce::String (pl.trackCount) + ")", ! ids.empty(), false, [app, id = pl.id, ids] { addToPlaylist (*app, id, ids); });
    return m;
}

void importPlaylistFile (AppContext& ctx)
{
    static std::unique_ptr<juce::FileChooser> chooser;
    chooser = std::make_unique<juce::FileChooser> ("Importer une playlist"_t, juce::File(), "*.m3u;*.m3u8;*.pls");
    auto* app = &ctx;
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [app] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (! file.existsAsFile()) return;
        juce::String err;
        const auto r = playlistfile::importInto (app->library(), file, err);
        app->library().notifyChanged();
        if (r.playlistId == 0) { app->showMessage ("Playlist non importée : "_t + err); return; }
        juce::String msg = "Playlist importée : "_t + file.getFileNameWithoutExtension() + " (" + juce::String (r.found) + " morceaux)"_t;
        if (! r.missing.isEmpty())
        {
            msg << "\n" << juce::String (r.missing.size()) << " introuvable(s) : "_t;
            for (int i = 0; i < juce::jmin (5, r.missing.size()); ++i) msg << (i > 0 ? ", " : "") << juce::File::createFileWithoutCheckingPath (r.missing[i]).getFileName();
            if (r.missing.size() > 5) msg << "…";
        }
        app->showMessage (msg);
        app->navigate ({ PageId::PlaylistDetail, juce::String (r.playlistId) });
    });
}

void exportPlaylistMenu (AppContext& ctx, juce::int64 id, juce::Component* target)
{
    auto* app = &ctx;
    auto run = [app, id] (playlistfile::Format format, bool relative)
    {
        static std::unique_ptr<juce::FileChooser> chooser;
        juce::String name;
        for (auto& pl : app->library().getPlaylists()) if (pl.id == id) name = pl.name;
        const auto ext = format == playlistfile::Format::PLS ? ".pls" : ".m3u8";
        chooser = std::make_unique<juce::FileChooser> ("Exporter la playlist"_t,
                                                       juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (juce::File::createLegalFileName (name) + ext),
                                                       juce::String ("*") + ext);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [app, id, format, relative, ext] (const juce::FileChooser& fc)
        {
            if (fc.getResult() == juce::File()) return;
            const auto f = fc.getResult().withFileExtension (ext);
            int skipped = 0;
            if (! playlistfile::exportFrom (app->library(), id, f, format, relative, skipped)) { app->showMessage ("Export impossible"_t); return; }
            app->showMessage ("Playlist exportée : "_t + f.getFileName()
                              + (skipped > 0 ? " (" + juce::String (skipped) + " piste(s) sans fichier propre non incluses : CUE, streaming)"_t : juce::String()));
        });
    };
    juce::PopupMenu m;
    m.addItem (".m3u8 (chemins relatifs)"_t, [run] { run (playlistfile::Format::M3U8, true); });
    m.addItem (".m3u8 (chemins absolus)"_t, [run] { run (playlistfile::Format::M3U8, false); });
    m.addItem (".pls (chemins relatifs)"_t, [run] { run (playlistfile::Format::PLS, true); });
    m.addItem (".pls (chemins absolus)"_t, [run] { run (playlistfile::Format::PLS, false); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void confirm (AppContext& ctx, const juce::String& title, const juce::String& message, const juce::String& button, std::function<void()> action)
{
    juce::ignoreUnused (ctx);
    auto options = juce::MessageBoxOptions().withTitle (title).withMessage (message).withButton (button).withButton ("Annuler"_t)
                                            .withIconType (juce::MessageBoxIconType::QuestionIcon);
    juce::AlertWindow::showAsync (options, [action] (int result) { if (result == 1 && action) action(); });
}

int removeDriveTracks (AppContext& ctx, const std::vector<TrackInfo>& tracks)
{
    auto* drive = dynamic_cast<GoogleDriveProvider*> (ctx.providers().getProvider ("gdrive"));
    if (drive == nullptr) return 0;
    juce::StringArray ids;
    for (auto& t : tracks) if (t.source == "gdrive") ids.add (t.externalId);
    drive->excludeFromLibrary (ids, ctx.library());
    return ids.size();
}

int removeNasAlbums (AppContext& ctx, const std::vector<AlbumInfo>& albums)
{
    int n = 0;
    for (auto& a : albums) if (a.fromNas()) n += ctx.library().removeAlbum (a.artist, a.title, "upnp");
    ctx.library().notifyChanged();
    return n;
}

int removeUnavailableNasAlbums (AppContext& ctx)
{
    juce::StringArray available;
    if (auto* upnp = dynamic_cast<UpnpProvider*> (ctx.providers().getProvider ("upnp")))
        for (auto& sv : upnp->getServers()) available.add ("upnp:" + sv.udn);
    const int n = ctx.library().removeNasSourcesExcept (available);
    ctx.library().notifyChanged();
    return n;
}

int purgeNas (AppContext& ctx)
{
    const int n = ctx.library().removeSourcePrefix ("upnp");
    ctx.library().notifyChanged();
    return n;
}

void showAlbumMenu (AppContext& ctx, const std::vector<AlbumInfo>& albums, juce::Component* target)
{
    if (albums.empty()) return;
    auto* app = &ctx;
    const bool single = albums.size() == 1;
    const auto& first = albums.front();
    juce::PopupMenu m;
    if (single) m.addSectionHeader (first.title + " — "_t + first.artist);
    if (single) m.addItem ("Modifier l'album…"_t, [app, first] { editAlbum (*app, first); });
    if (single) m.addItem ("Informations…"_t, [app, first] { app->showDetails (app->library().getAlbumTracks (first.artist, first.title, first.group), first.title); });
    else m.addSectionHeader (juce::String ((int) albums.size()) + " albums sélectionnés"_t);

    m.addItem ("Lire"_t, [app, albums] { app->playTracks (albumTracks (*app, albums), 0); });
    m.addItem ("Ajouter à la file d'attente"_t, [app, albums] { app->enqueue (albumTracks (*app, albums)); });
    m.addSubMenu ("Ajouter à une playlist"_t, playlistSubmenu (ctx, trackIds (albumTracks (ctx, albums))));
    if (single)
    {
        const bool fav = ctx.library().isAlbumFavourite (first.artist, first.title);
        m.addItem (fav ? "Retirer des favoris"_t : "Ajouter aux favoris"_t, [app, first, fav]
        {
            app->library().setAlbumFavourite (first.artist, first.title, ! fav);
            app->showMessage (fav ? "Album retiré des favoris"_t : "Album ajouté aux favoris"_t);
            app->library().notifyChanged();
        });
        m.addItem ("Voir l'artiste"_t, [app, first] { app->navigate ({ PageId::ArtistDetail, first.artist }); });
    }
    m.addSeparator();
    m.addItem ("Analyser / Convertir dans AuraEngine X"_t, [app, albums] { app->sendToAuraEngine (albumTracks (*app, albums)); });

    std::vector<AlbumInfo> drive;
    for (auto& a : albums) if (a.fromDrive) drive.push_back (a);
    if (! drive.empty())
    {
        m.addSeparator();
        m.addItem (drive.size() > 1 ? "Retirer les "_t + juce::String ((int) drive.size()) + " albums Google Drive de la bibliothèque"_t
                                    : juce::String ("Retirer de la bibliothèque (album Google Drive)"_t), [app, drive]
        {
            confirm (*app, "Retirer de la bibliothèque"_t,
                     juce::String ((int) drive.size()) + " album(s) Google Drive quittent la bibliothèque. Les fichiers restent sur Drive ; "_t
                     "page Google Drive › « Remettre les morceaux retirés » pour les retrouver."_t,
                     "Retirer"_t, [app, drive]
            {
                std::vector<TrackInfo> tracks;
                for (auto& t : albumTracks (*app, drive)) if (t.source == "gdrive") tracks.push_back (t);
                const int n = removeDriveTracks (*app, tracks);
                app->showMessage (juce::String (n) + " morceau(x) Google Drive retiré(s) de la bibliothèque"_t);
            });
        });
    }

    std::vector<AlbumInfo> nas;
    for (auto& a : albums) if (a.fromNas()) nas.push_back (a);
    m.addSeparator();
    const auto label = nas.empty() ? juce::String ("NAS") : ctx.networkSourceLabel (nas.front().nasSource);
    m.addItem (nas.size() > 1 ? "Retirer les "_t + juce::String ((int) nas.size()) + " albums " + label + " de la bibliothèque"_t
                              : "Retirer de la bibliothèque (album "_t + label + ")",
               ! nas.empty(), false, [app, nas]
    {
        confirm (*app, "Retirer de la bibliothèque"_t,
                 juce::String ((int) nas.size()) + " album(s) du NAS seront retirés de la bibliothèque. Les fichiers restent sur le serveur."_t,
                 "Retirer"_t, [app, nas]
        {
            const int n = removeNasAlbums (*app, nas);
            app->showMessage (juce::String (n) + " morceau(x) du NAS retiré(s) de la bibliothèque"_t);
        });
    });
    if (! nas.empty())
    {
        const auto server = nas.front().nasSource;
        const int count = ctx.library().countAlbumsFromSourcePrefix (server);
        m.addItem ("Retirer tous les albums de ce serveur ("_t + juce::String (count) + ")", [app, server, count]
        {
            confirm (*app, "Retirer le serveur de la bibliothèque"_t,
                     juce::String (count) + " album(s) de ce serveur seront retirés de la bibliothèque (les fichiers restent sur le NAS)."_t,
                     "Retirer"_t, [app, server]
            {
                const int n = app->library().removeSourcePrefix (server);
                app->library().notifyChanged();
                app->showMessage (juce::String (n) + " morceau(x) retiré(s)"_t);
            });
        });
    }
    else if (std::any_of (albums.begin(), albums.end(), [] (const AlbumInfo& a) { return a.source == "local"; }))
    {
        m.addItem ("Fichiers locaux : retirez leur dossier dans Réglages › Bibliothèque"_t, false, false, nullptr);
    }

    auto opts = juce::PopupMenu::Options();
    if (target != nullptr) opts = opts.withTargetComponent (target).withMousePosition();
    m.showMenuAsync (opts);
}

juce::var dragPayload (const std::vector<juce::int64>& ids, const juce::String& label)
{
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> list;
    for (auto id : ids) list.add (id);
    o->setProperty ("nxTracks", list);
    o->setProperty ("label", label);
    return juce::var (o);
}

std::vector<juce::int64> idsFromPayload (const juce::var& payload)
{
    std::vector<juce::int64> ids;
    if (auto* a = payload.getProperty ("nxTracks", {}).getArray())
        for (auto& v : *a) ids.push_back ((juce::int64) v);
    return ids;
}

} // namespace nx::actions
