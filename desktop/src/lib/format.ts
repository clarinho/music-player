import { BackendError } from './bridge';
import type { Job } from './types';

export function duration(seconds: number | null | undefined): string {
  if (seconds == null || !Number.isFinite(seconds) || seconds < 0) return '–:––';
  const s = Math.floor(seconds);
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), r = s % 60;
  return h ? `${h}:${String(m).padStart(2, '0')}:${String(r).padStart(2, '0')}` : `${m}:${String(r).padStart(2, '0')}`;
}

export function longDuration(seconds: number): string {
  const minutes = Math.round(seconds / 60);
  if (minutes < 60) return `${minutes} min`;
  return `${Math.floor(minutes / 60)} h ${minutes % 60} min`;
}

export function bytes(value: number | null | undefined): string {
  if (!value || value < 0) return '';
  const units = ['B', 'KB', 'MB', 'GB'];
  let n = value, i = 0;
  while (n >= 1024 && i < units.length - 1) { n /= 1024; i++; }
  return `${n.toFixed(i && n < 10 ? 1 : 0)} ${units[i]}`;
}

export function plural(n: number, word: string, many = `${word}s`): string {
  return `${n.toLocaleString()} ${n === 1 ? word : many}`;
}

export function fileName(path: string | undefined): string {
  return path ? path.split(/[\\/]/).pop() ?? path : '';
}

const messages: Record<string, string> = {
  missing_dependency: 'A required tool is not installed',
  file_unavailable: 'The file is missing or unreadable',
  busy: 'Four jobs are already running. Wait for one to finish',
  provider_error: 'The provider could not be reached',
  no_matches: 'No matching downloads were found',
  timeout: 'The operation timed out',
  unsupported_source: 'Unsupported link',
  not_found: 'Not found; the link may be private or removed',
  downloader_outdated: 'yt-dlp looks out of date',
  engine_unavailable: 'The music engine could not start',
  engine_disconnected: 'The music engine disconnected',
  engine_stopped: 'The music engine stopped',
};

/** A short, accurate sentence for a backend error. The backend's own message is kept
 * where it carries the specifics (which tool is missing, which URL form is accepted). */
export function errorText(error: unknown): string {
  if (error instanceof BackendError) {
    if (error.code === 'invalid_argument' || error.code === 'unsupported_source' || error.code === 'missing_dependency') return error.message;
    const known = messages[error.code];
    return known && !error.message ? known : error.message || known || 'Something went wrong';
  }
  return error instanceof Error ? error.message : String(error);
}

const stateLabels: Record<string, string> = {
  queued: 'Queued', discovering: 'Finding files', scanning: 'Scanning', resolving: 'Reading link',
  searching: 'Searching for matches', matching: 'Finding matches', awaiting_confirmation: 'Choose a match', downloading: 'Downloading',
  indexing: 'Adding to library', extracting: 'Extracting', completed: 'Done', failed: 'Failed',
  cancelled: 'Cancelled', interrupted: 'Interrupted',
};
export const jobStateLabel = (job: Job) => stateLabels[job.state] ?? job.state;

export const providerLabel: Record<string, string> = { spotify: 'Spotify', apple: 'Apple Music', youtube: 'YouTube', soundcloud: 'SoundCloud' };

/** "Spotify playlist", "YouTube Music album", … */
export function collectionLabel(job: Job): string {
  const provider = job.provider === 'youtube' && job.kind === 'album' ? 'YouTube Music' : providerLabel[job.provider ?? ''] ?? 'Link';
  return `${provider} ${job.kind ?? 'playlist'}`;
}

/** Providers whose songs are matched against YouTube and must be confirmed one by one. */
export const needsMatch = (provider: string | undefined) => provider === 'spotify' || provider === 'apple';
