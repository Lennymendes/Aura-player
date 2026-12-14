// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Library actions shared by the lists, grids, sidebar and drag & drop: playlists, favourites, NAS clean-up,
// AuraEngine X. Menus are asynchronous; the functions that change the library return what they did (tests).
#pragma once

#include "AppContext.h"

namespace nx::actions
{
std::vector<juce::int64> trackIds (const std::vector<TrackInfo>& tracks);
std::vector<TrackInfo> albumTracks (AppContext& ctx, const std::vector<AlbumInfo>& albums);

/** "Ajouter à une playlist" submenu: "Nouvelle playlist…" then every playlist. */
juce::PopupMenu playlistSubmenu (AppContext& ctx, std::vector<juce::int64> ids);
int addToPlaylist (AppContext& ctx, juce::int64 playlistId, const std::vector<juce::int64>& ids);
/** Asks for a name, creates the playlist with the tracks. */
void promptNewPlaylist (AppContext& ctx, std::vector<juce::int64> ids);
juce::int64 createPlaylistWith (AppContext& ctx, const juce::String& name, const std::vector<juce::int64>& ids);

/** Metadata editor (pencil): album name, artist, year and a local cover image; the library updates immediately. */
void editAlbum (AppContext& ctx, const AlbumInfo& album);
/** Same editor for one track (title, artist, number), pre-filled with its tags; the page refreshes on save. */
void editTrack (AppContext& ctx, const TrackInfo& track);

/** Right click on album cards (one or a selection). */
void showAlbumMenu (AppContext& ctx, const std::vector<AlbumInfo>& albums, juce::Component* target);

/** NAS clean-up. Return the number of tracks removed. */
/** Google Drive tracks out of the library, and left out of the next syncs (Drive page: « Remettre »). */
int removeDriveTracks (AppContext& ctx, const std::vector<TrackInfo>& tracks);
int removeNasAlbums (AppContext& ctx, const std::vector<AlbumInfo>& albums);
int removeUnavailableNasAlbums (AppContext& ctx);
int purgeNas (AppContext& ctx);
/** Asks before a removal (async), then runs it. */
/** Playlists: import a .m3u / .m3u8 / .pls (a report of what was not found), export one as .m3u8 or .pls. */
void importPlaylistFile (AppContext& ctx);
void exportPlaylistMenu (AppContext& ctx, juce::int64 playlistId, juce::Component* target);
void confirm (AppContext& ctx, const juce::String& title, const juce::String& message, const juce::String& button, std::function<void()> action);

/** Drag & drop payload: { "nxTracks": [ids], "label": "…" }. */
juce::var dragPayload (const std::vector<juce::int64>& ids, const juce::String& label);
std::vector<juce::int64> idsFromPayload (const juce::var& payload);
}
