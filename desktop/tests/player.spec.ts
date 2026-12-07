import { expect, test, type Page } from '@playwright/test';

// One backend instance serves the whole file, so tests run in order and build on each other.
test.describe.configure({ mode: 'serial' });

let page: Page;
const backend = (method: string, params: Record<string, unknown> = {}) =>
  page.evaluate(async ([m, p]) => (await (await fetch('/__bridge/call', { method: 'POST', body: JSON.stringify({ method: m, params: p }) })).json()), [method, params] as const);

test.beforeAll(async ({ browser }) => {
  page = await browser.newPage();
  await page.goto('/');
  await expect(page.getByRole('button', { name: 'Songs' })).toBeVisible();
});
test.afterAll(() => page.close());

test('scans a folder into the library', async () => {
  await page.getByRole('button', { name: 'Add folder' }).first().click();
  await expect(page.getByRole('row', { name: /Northern Lights/ })).toBeVisible();
  await expect(page.getByText('5 songs')).toBeVisible();
});

test('search, albums and track-number order', async () => {
  await page.getByLabel('Search library').fill('mira');
  await expect(page.getByRole('row', { name: /Low Tide/ })).toBeVisible();
  await expect(page.getByRole('row', { name: /Northern Lights/ })).toHaveCount(0);
  await page.getByLabel('Clear search').click();

  await page.getByRole('button', { name: 'Albums' }).click();
  await page.getByRole('button', { name: /Polar/ }).click();
  const rows = page.getByRole('row', { name: /Aurora Static/ });
  await expect(rows.nth(0)).toContainText('Northern Lights'); // track 1 before track 2
  await expect(rows.nth(1)).toContainText('Glass Harbour');
});

test('plays, pauses and feeds the visualizer', async () => {
  await page.getByRole('row', { name: /Northern Lights/ }).dblclick();
  const bar = page.getByRole('contentinfo', { name: 'Player' });
  await expect(bar.getByText('Northern Lights')).toBeVisible();
  await expect(bar.getByRole('button', { name: 'Pause' })).toBeVisible();
  await expect.poll(async () => (await backend('analysis.state')).result.energy, { timeout: 15_000 }).toBeGreaterThan(0);
  // The original particle module sees the backend spectrum as bass through the adapter.
  await expect.poll(() => page.evaluate(() => (window as any).__visualizer.level.bass), { timeout: 10_000 }).toBeGreaterThan(0.2);

  await bar.getByRole('button', { name: 'Pause' }).click();
  await expect(bar.getByRole('button', { name: 'Play', exact: true })).toBeVisible();
  // Paused output must be silent so the visualizer cannot pulse.
  await expect.poll(async () => (await backend('analysis.state')).result.energy).toBe(0);
  await expect.poll(() => page.evaluate(() => (window as any).__visualizer.level.bass)).toBeLessThan(0.01);

  await bar.getByRole('button', { name: 'Next' }).click();
  await expect(bar.getByText('Glass Harbour')).toBeVisible();
});

test('queue panel shows upcoming songs', async () => {
  await page.getByRole('button', { name: 'Queue', exact: true }).click();
  const queue = page.getByRole('complementary', { name: 'Queue' });
  await expect(queue.getByText('Now playing')).toBeVisible();
  await page.getByRole('button', { name: 'Close queue' }).click();
});

test('creates, fills, reorders and deletes a playlist', async () => {
  await page.getByRole('button', { name: 'Songs' }).click();
  await page.getByRole('button', { name: 'New playlist' }).click();
  await page.getByPlaceholder('Playlist name').fill('Evening');
  await page.getByPlaceholder('Playlist name').press('Enter');
  await expect(page.getByRole('heading', { name: 'Evening' })).toBeVisible();

  for (const title of ['Quiet Room', 'Low Tide']) {
    await page.getByRole('button', { name: 'Songs' }).click();
    await page.getByRole('row', { name: new RegExp(title) }).click({ button: 'right' });
    await page.getByRole('menuitem', { name: 'Add to playlist' }).click();
    await page.getByRole('menuitem', { name: 'Evening' }).click();
    await expect(page.getByText('Added to Evening')).toBeVisible();
  }
  await page.getByRole('button', { name: /Evening/ }).click();
  const rows = page.getByRole('row', { name: / by / });
  await expect(rows).toHaveCount(2);
  await expect(rows.nth(0)).toContainText('Quiet Room');

  await rows.nth(1).focus();
  await page.keyboard.press('Alt+ArrowUp');
  await expect(rows.nth(0)).toContainText('Low Tide');
  const id = (await backend('playlists.list')).result.find((p: { name: string }) => p.name === 'Evening').id;
  const stored = (await backend('playlists.get', { id })).result.items.map((t: { title: string }) => t.title);
  expect(stored).toEqual(['Low Tide', 'Quiet Room']);

  await page.getByRole('button', { name: 'Playlist options' }).click();
  await page.getByRole('menuitem', { name: 'Delete playlist' }).click();
  await page.getByRole('dialog', { name: 'Delete playlist?' }).getByRole('button', { name: 'Delete' }).click();
  await expect(page.getByRole('button', { name: /Evening/ })).toHaveCount(0);
});

test('edits track info without touching the file', async () => {
  await page.getByRole('row', { name: /Paper Planes/ }).click({ button: 'right' });
  await page.getByRole('menuitem', { name: 'Edit info' }).click();
  const dialog = page.getByRole('dialog', { name: 'Edit info' });
  await dialog.getByLabel('Title').fill('Paper Planes (Edit)');
  await dialog.getByRole('button', { name: 'Save' }).click();
  await expect(page.getByRole('row', { name: /Paper Planes \(Edit\)/ })).toBeVisible();
});

test('Spotify import downloads only after a match is confirmed', async () => {
  await page.getByRole('button', { name: /^Imports/ }).click();
  const card = page.getByRole('article', { name: 'Midnight Signal' });
  await expect(card).toBeVisible();
  await expect(card.getByText('Same length')).toBeVisible();
  const download = card.getByRole('button', { name: 'Download selected' });
  await expect(download).toBeDisabled();
  const jobId = '6f1d2c1e-3b0a-4c1e-9a55-000000000001';
  expect((await backend('jobs.get', { id: jobId })).result.state).toBe('awaiting_confirmation');

  await card.getByText('Midnight Signal (Live at the Roundhouse)').click();
  await expect(download).toBeEnabled();
  await download.click();
  await expect.poll(async () => (await backend('jobs.get', { id: jobId })).result.state, { timeout: 20_000 }).toBe('completed');
  const job = (await backend('jobs.get', { id: jobId })).result;
  expect(job.selectedUrl).toBe('https://www.youtube.com/watch?v=bcdefghijkl');
  await expect(card).toHaveCount(0);
  await page.getByRole('button', { name: 'Songs' }).click();
  await expect(page.getByRole('row', { name: /Midnight Signal/ })).toBeVisible();
});

test('playlist import lists every song and downloads only the chosen ones', async () => {
  await page.getByRole('button', { name: /^Imports/ }).click();
  await page.getByLabel('Song, playlist or album link').fill('https://open.spotify.com/playlist/0123456789012345678901?si=x');
  await page.getByRole('button', { name: 'Import', exact: true }).click();
  const card = page.getByRole('article', { name: 'Night Drive' });
  await expect(card).toBeVisible();
  const songs = card.getByRole('list', { name: /Songs in/ }).getByRole('listitem');
  await expect(songs).toHaveCount(3);
  await expect(card.getByText('Select all')).toBeVisible({ timeout: 20_000 });
  // The fixture's only YouTube result is a poor match, so nothing starts selected.
  const download = card.getByRole('button', { name: /^Download/ });
  await expect(download).toBeDisabled();
  await expect(card.getByText(/3 matches are uncertain/)).toBeVisible();

  await card.getByLabel('Select all').check();
  await expect(download).toHaveText('Download 3 songs');
  await card.getByLabel('Include Paper Planes').uncheck();
  await expect(download).toHaveText('Download 2 songs');

  // Compare and change a match, then search again for one song.
  await songs.nth(0).getByRole('button', { name: /Candidate/ }).click();
  await expect(card.getByRole('radiogroup', { name: 'Matches for Northern Lights' })).toBeVisible();
  await card.getByLabel('Search YouTube again').fill('Aurora Lane Northern Lights official');
  await card.getByRole('button', { name: 'Search', exact: true }).click();
  await expect(songs.nth(0).getByRole('button', { name: /Candidate/ })).toBeVisible();

  const jobs = (await backend('jobs.list')).result as { id: string; type: string }[];
  const id = jobs.find(j => j.type === 'collection')!.id;
  expect((await backend('jobs.get', { id })).result.state).toBe('awaiting_confirmation');
  await download.click();
  await expect.poll(async () => (await backend('jobs.get', { id })).result.state, { timeout: 30_000 }).toBe('completed');
  const items = (await backend('jobs.get', { id })).result.items as { state: string }[];
  expect(items.map(i => i.state)).toEqual(['completed', 'completed', 'skipped']);
  await expect(card).toHaveCount(0);
  await expect(page.getByText('2 songs added')).toBeVisible();
  await page.getByRole('button', { name: 'Songs' }).click();
  // Saved with the playlist's own title and artist, not the matched video's.
  await expect(page.getByRole('row', { name: /Northern Lights.*Aurora Lane/ })).toBeVisible();
  await expect(page.getByRole('row', { name: /Glass Harbour - Remastered 2011.*Polar, Low Tide/ })).toBeVisible();
});

test('update banner and outdated yt-dlp: update, then retry', async () => {
  const banner = page.getByRole('status').filter({ hasText: 'Local Music 9.9.9' });
  await expect(banner).toBeVisible();
  await expect(banner).toContainText('yt-dlp 2020.01.01 is out of date (2099.01.01 is current)');

  await page.getByRole('button', { name: /^Imports/ }).click();
  await page.getByLabel('Song, playlist or album link').fill('https://youtu.be/zyxwvutsrqp');
  await page.getByRole('button', { name: 'Import', exact: true }).click();
  const row = page.getByRole('listitem').filter({ hasText: 'youtu' }).filter({ hasText: 'Failed' });
  await expect(row).toContainText('usually means yt-dlp is out of date (you have 2020.01.01)');
  await expect(page.getByText('usually means yt-dlp is out of date. Update it from Imports')).toBeVisible();

  await row.getByRole('button', { name: 'Update yt-dlp and retry' }).click();
  await expect(page.getByText('yt-dlp updated to 2099.01.01')).toBeVisible({ timeout: 20_000 });
  await expect(page.getByRole('listitem').filter({ hasText: 'zyxwvutsrqp' }).filter({ hasText: 'Done' })).toBeVisible({ timeout: 20_000 });
  // yt-dlp is current now; only the app release remains in the banner.
  await expect(banner).not.toContainText('yt-dlp');
  await banner.getByRole('button', { name: 'Dismiss' }).click();
  await expect(banner).toHaveCount(0);
});

test('rejects unsupported links with the backend message', async () => {
  await page.getByRole('button', { name: /^Imports/ }).click();
  await page.getByLabel('Song, playlist or album link').fill('https://music.apple.com/us/playlist/road-trip/pl.u-0123456789');
  await page.getByRole('button', { name: 'Import', exact: true }).click();
  await expect(page.getByText('Apple Music playlists aren’t supported yet'.replace('’', "'"))).toBeVisible();
});

test('visualizer menu: presets, custom, persistence, Esc', async () => {
  await page.getByRole('button', { name: 'Visualizer settings' }).click();
  const menu = page.getByRole('dialog', { name: 'Visualizer' });
  await menu.getByRole('button', { name: 'Debug', exact: true }).click();
  expect(await page.evaluate(() => (window as any).__visualizer.options.pulse)).toBe(0.32);
  await menu.getByRole('button', { name: 'Calm' }).click();
  await expect(menu.getByRole('button', { name: 'Calm' })).toHaveAttribute('aria-pressed', 'true');
  await menu.getByRole('slider', { name: 'Sensitivity', exact: true }).focus();
  await page.keyboard.press('ArrowRight');
  await expect(menu.getByText('Custom', { exact: true })).toBeVisible();
  await menu.getByRole('button', { name: 'torus' }).click();
  const saved = await page.evaluate(() => JSON.parse(localStorage.getItem('localmusic.visualizer.v2') ?? '{}'));
  expect(saved.shape).toBe('torus');
  expect(saved.preset).toBe('Custom');
  await page.keyboard.press('Escape');
  await expect(menu).toHaveCount(0);
});
