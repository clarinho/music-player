// Reports playback to the Tauri host, which shows it as Discord Rich Presence.
// The host turns position into start/end timestamps (Discord's live progress bar), dedupes
// and rate-limits. Here we only skip reports that cannot change what Discord shows.
import type { PlayerState, Track } from './types';

interface Playback {
  trackId: number; title: string; artist: string; album: string;
  duration: number; position: number; playing: boolean;
  artworkUrl: string | null; sourceUrl: string | null;
}

let last: { key: string; startedAt: number } | null = null;
const testMode = import.meta.env.MODE === 'e2e';

export function reportPresence(player: PlayerState, track: Track | null) {
  if (testMode) return;
  const playing = player.status === 'playing' && !player.paused;
  let playback: Playback | null = null;
  if (track && playing) {
    playback = {
      trackId: track.id, title: track.title, artist: track.artist, album: track.album,
      duration: player.duration || track.duration || 0, position: player.position, playing,
      artworkUrl: typeof track.metadata?.artworkUrl === 'string' ? track.metadata.artworkUrl : null,
      sourceUrl: track.source_url ?? (typeof track.metadata?.sourceUrl === 'string' ? track.metadata.sourceUrl : null),
    };
  }
  const key = playback ? JSON.stringify([playback.trackId, playback.title, playback.artist, playback.album, playback.duration, playback.artworkUrl]) : 'idle';
  // Wall-clock time the track would have started at; a jump means a seek.
  const startedAt = playback ? Date.now() - playback.position * 1000 : 0;
  if (last && last.key === key && Math.abs(last.startedAt - startedAt) < 2000) return;
  last = { key, startedAt };
  void import('@tauri-apps/api/core')
    .then(({ invoke }) => invoke('discord_presence', { playback }))
    .catch(() => { last = null; });
}
