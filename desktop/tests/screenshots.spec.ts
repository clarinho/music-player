import { expect, test, type Page } from '@playwright/test';

// Regenerates the README screenshots in docs/screenshots from the made-up fixture library.
// Run with: npm run screenshots   (skipped by `npm test`)
test.describe.configure({ mode: 'serial' });
test.skip(!process.env.SCREENSHOTS, 'Set SCREENSHOTS=1 to regenerate the README screenshots');

const out = (name: string) => `../docs/screenshots/${name}.png`;
let page: Page;

test.beforeAll(async ({ browser }) => {
  page = await browser.newPage({ viewport: { width: 1440, height: 900 }, deviceScaleFactor: 1 });
  await page.goto('/');
  await expect(page.getByRole('button', { name: 'Songs' })).toBeVisible();
  await page.getByRole('button', { name: 'Add folder' }).first().click();
  await expect(page.getByText('5 songs')).toBeVisible();
  // The fixture update banner advertises a made-up release; keep it out of the pictures.
  const banner = page.getByRole('status').filter({ hasText: 'Local Music 9.9.9' });
  await banner.getByRole('button', { name: 'Dismiss' }).click().catch(() => {});
  await page.getByRole('button', { name: 'Visualizer settings' }).click();
  await page.getByRole('dialog', { name: 'Visualizer' }).getByRole('button', { name: 'Debug', exact: true }).click();
  await page.keyboard.press('Escape');
});
test.afterAll(() => page.close());

/** Let the visualizer react to the music for a moment before the picture is taken. */
async function settle() {
  await page.mouse.move(1430, 10);
  await page.waitForTimeout(2500);
}

test('library', async () => {
  await page.getByRole('row', { name: /Northern Lights/ }).dblclick();
  await expect(page.getByRole('contentinfo', { name: 'Player' }).getByRole('button', { name: 'Pause' })).toBeVisible();
  await settle();
  await page.screenshot({ path: out('library') });
});

test('now playing', async () => {
  await page.getByRole('button', { name: 'Now playing view' }).click();
  await settle();
  await page.screenshot({ path: out('now-playing') });
  await page.keyboard.press('Escape');
});

test('visualizer settings', async () => {
  await page.getByRole('button', { name: 'Songs', exact: true }).click();
  await page.getByRole('button', { name: 'Visualizer settings' }).click();
  await expect(page.getByRole('dialog', { name: 'Visualizer' })).toBeVisible();
  await page.waitForTimeout(2500);
  await page.screenshot({ path: out('visualizer') });
  await page.keyboard.press('Escape');
});

test('playlist import', async () => {
  await page.getByRole('button', { name: /^Imports/ }).click();
  await page.getByLabel('Song, playlist or album link').fill('https://open.spotify.com/playlist/0123456789012345678901');
  await page.getByRole('button', { name: 'Import', exact: true }).click();
  const card = page.getByRole('article', { name: 'Night Drive' });
  await expect(card.getByText('Select all')).toBeVisible({ timeout: 20_000 });
  await card.getByLabel('Select all').check();
  await card.getByLabel('Include Paper Planes').uncheck();
  await card.getByRole('listitem').nth(0).getByRole('button', { name: /Official Audio/ }).click();
  await settle();
  await card.scrollIntoViewIfNeeded();
  await page.screenshot({ path: out('playlist-import') });
});

test('song match', async () => {
  const card = page.getByRole('article', { name: 'Midnight Signal' });
  await card.getByText('Midnight Signal (Live at the Roundhouse)').click();
  await card.scrollIntoViewIfNeeded();
  await settle();
  await page.screenshot({ path: out('song-match') });
});
