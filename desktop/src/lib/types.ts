// Shapes returned by the backend (docs/API.md, protocol version 1).

export interface TrackMetadata {
  codec?: string;
  sampleRate?: number;
  channels?: number;
  albumArtist?: string;
  genre?: string;
  date?: string;
  trackNumber?: string;
  hasEmbeddedArtwork?: boolean;
  artworkUrl?: string | null;
  sourceUrl?: string;
  downloadUrl?: string;
  metadataQuality?: 'title_only' | 'spotify_api';
  [key: string]: unknown;
}

export interface Track {
  id: number;
  path: string;
  title: string;
  artist: string;
  album: string;
  duration: number;
  liked: number;
  missing: number;
  play_count: number;
  last_played: string | null;
  added_at: string;
  size: number;
  modified: number;
  source_url: string | null;
  metadata: TrackMetadata;
  position?: number; // playlist position, playlists.get only
}

export interface Page<T> { total: number; items: T[] }

export interface Album { album: string; artist: string; tracks: number; duration: number }
export interface Artist { artist: string; tracks: number }

export interface Playlist { id: number; name: string; created_at?: string; tracks?: number }
export interface PlaylistDetail extends Playlist { items: Track[] }

export type PlayerStatus = 'stopped' | 'loading' | 'playing' | 'paused' | 'error';
export type RepeatMode = 'off' | 'one' | 'all';

export interface PlayerState {
  status: PlayerStatus;
  paused: boolean;
  position: number;
  duration: number;
  volume: number;
  shuffle: boolean;
  repeat: RepeatMode;
  queue: number[];
  playOrder: number[];
  queueIndex: number;
  trackId: number | null;
}

export type JobState =
  | 'queued' | 'discovering' | 'scanning' | 'resolving' | 'searching' | 'matching' | 'awaiting_confirmation'
  | 'downloading' | 'indexing' | 'extracting' | 'completed' | 'failed' | 'cancelled' | 'interrupted';

export interface Candidate { id: string; url: string; title?: string; artist?: string; duration?: number | null; score?: number }

export type ItemState =
  | 'pending' | 'searching' | 'matched' | 'no_match' | 'ready' | 'in_library'
  | 'queued' | 'downloading' | 'indexing' | 'completed' | 'duplicate' | 'failed' | 'skipped';

/** One song of a playlist/album import. Spotify/Apple songs carry YouTube candidates to confirm. */
export interface CollectionItem {
  title: string;
  artist?: string;
  album?: string;
  duration?: number | null;
  sourceUrl: string;
  artworkUrl?: string | null;
  state: ItemState;
  selected?: boolean;
  candidates?: Candidate[];
  confidence?: 'high' | 'low' | 'none';
  selectedId?: string;
  query?: string;
  trackId?: number;
  error?: { code: string; message: string };
}

export interface Job {
  id: string;
  type: 'scan' | 'import' | 'collection' | 'artwork' | 'tools';
  state: JobState;
  createdAt: string;
  updatedAt: string;
  error?: { code: string; message: string };
  // scan
  path?: string;
  total?: number;
  processed?: number;
  imported?: number;
  skipped?: number;
  failed?: number;
  currentFile?: string;
  errors?: { path: string; message: string }[];
  // import
  url?: string;
  provider?: 'spotify' | 'apple' | 'youtube' | 'soundcloud';
  metadata?: { title?: string; artist?: string; album?: string; duration?: number; metadataQuality?: string; artworkUrl?: string | null };
  candidates?: Candidate[];
  selectedUrl?: string;
  query?: string;
  downloadedBytes?: number | null;
  totalBytes?: number | null;
  trackId?: number;
  duplicate?: boolean;
  confidence?: 'high' | 'low' | 'none';
  // collection (playlist or album)
  kind?: 'playlist' | 'album';
  name?: string;
  artist?: string;
  artworkUrl?: string | null;
  partial?: boolean;
  items?: CollectionItem[];
  current?: number;
  completedCount?: number;
  failedCount?: number;
}

export interface AnalysisFrame {
  trackId: number | null;
  position: number;
  enabled: boolean;
  ready: boolean;
  complete: boolean;
  bands: number[];
  bass: number;
  energy: number;
  error?: string | null;
}

export interface SystemInfo {
  version: string;
  protocolVersion: number;
  dataDirectory: string;
  platform: string;
  audioEngine: string;
  tools: Record<'ffprobe' | 'ffmpeg' | 'yt-dlp', string | null>;
}

export type BackendEvent =
  | { event: 'player.changed'; data: PlayerState }
  | { event: 'player.error'; data: { message: string } }
  | { event: 'job.changed'; data: Job }
  | { event: 'library.changed'; data: Record<string, never> }
  | { event: 'analysis.frame'; data: AnalysisFrame }
  | { event: 'backend.disconnected'; data: Record<string, never> };

export const TERMINAL: ReadonlySet<JobState> = new Set(['completed', 'failed', 'cancelled', 'interrupted']);
