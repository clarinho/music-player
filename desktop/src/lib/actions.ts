import { Disc3, Heart, HeartOff, ListEnd, ListPlus, ListStart, Pencil, Plus, Trash2, UserRound, X } from 'lucide-svelte';
import { app } from './app.svelte';
import { ui, type MenuItem } from './ui.svelte';
import type { Track } from './types';

export interface TrackMenuOptions {
  /** Present when the list is a playlist: removes this occurrence. */
  removeFromPlaylist?: () => void;
}

export function playlistItems(ids: number[]): MenuItem[] {
  return [
    { label: 'New playlist', icon: Plus, action: async () => {
      const id = await app.createPlaylist(`New playlist ${app.playlists.length + 1}`, ids);
      if (id) { app.go({ kind: 'playlist', id }); app.notify('Playlist created'); }
    } },
    ...(app.playlists.length ? [{ label: '', separator: true }] : []),
    ...app.playlists.map(p => ({ label: p.name, action: () => app.addToPlaylist(p.id, ids) })),
  ];
}

export function trackMenu(track: Track, options: TrackMenuOptions = {}): MenuItem[] {
  const items: MenuItem[] = [
    { label: 'Play next', icon: ListStart, action: () => app.playNext(track.id), disabled: !!track.missing },
    { label: 'Add to queue', icon: ListEnd, action: () => app.enqueue([track.id]), disabled: !!track.missing },
    { label: 'Add to playlist', icon: ListPlus, items: () => playlistItems([track.id]) },
    { label: '', separator: true },
    { label: track.liked ? 'Remove from Liked' : 'Add to Liked', icon: track.liked ? HeartOff : Heart, action: () => app.like(track) },
  ];
  if (track.album) items.push({ label: 'Go to album', icon: Disc3, action: () => app.go({ kind: 'album', album: track.album, artist: track.artist }) });
  if (track.artist) items.push({ label: 'Go to artist', icon: UserRound, action: () => app.go({ kind: 'artist', artist: track.artist }) });
  items.push({ label: 'Edit info', icon: Pencil, action: () => { ui.editing = track; } });
  items.push({ label: '', separator: true });
  if (options.removeFromPlaylist) items.push({ label: 'Remove from this playlist', icon: X, action: options.removeFromPlaylist });
  items.push({
    label: 'Remove from library', icon: Trash2, danger: true,
    action: () => ui.ask({
      title: 'Remove from library?',
      body: `“${track.title}” will be removed from your library, playlists and queue. The audio file stays on disk.`,
      action: 'Remove', danger: true,
      run: () => app.run('library.remove', { id: track.id }).then(() => {}),
    }),
  });
  return items;
}
