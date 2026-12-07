//! Discord Rich Presence: "Listening to Local Music" with title, artist, album, cover and a
//! live progress bar (Discord draws the bar from the start/end timestamps).
//!
//! The frontend reports playback whenever it changes. Covers are resolved to public URLs
//! (Discord cannot show local files), then a worker thread owns the IPC socket, reconnects
//! when Discord starts later or restarts, drops redundant updates and respects Discord's
//! rate limit (about 5 activity updates per 20 s).

use discord_rich_presence::{activity::{Activity, ActivityType, Assets, Button, StatusDisplayType, Timestamps}, DiscordIpc, DiscordIpcClient};
use serde::Deserialize;
use std::{collections::HashMap, sync::{atomic::{AtomicU64, Ordering}, mpsc, Mutex}, time::{Duration, Instant, SystemTime, UNIX_EPOCH}};

#[derive(Deserialize, Clone, Debug, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Playback {
    pub track_id: i64,
    pub title: String,
    pub artist: String,
    pub album: String,
    /// Seconds; 0 when unknown.
    pub duration: f64,
    /// Seconds into the track at the moment the frontend sent this.
    pub position: f64,
    pub playing: bool,
    /// Remote artwork from an import (YouTube/SoundCloud thumbnail, Spotify cover).
    pub artwork_url: Option<String>,
    /// Page the track was imported from, shown as a button.
    pub source_url: Option<String>,
}

struct Update { seq: u64, playback: Option<Playback>, cover: Option<String> }

pub struct Presence {
    sender: Mutex<mpsc::Sender<Update>>,
    seq: AtomicU64,
    covers: tokio::sync::Mutex<HashMap<String, Option<String>>>,
    http: reqwest::Client,
    lookup: bool,
}

/// The "Local Music" Discord application (public ID, not a secret).
const DEFAULT_CLIENT_ID: &str = "1579575544729837691";

/// Client ID of the Discord application whose name appears as "Listening to …".
/// Runtime env var first, then one baked in at build time, then the default app.
fn client_id() -> Option<String> {
    std::env::var("LOCALMUSIC_DISCORD_CLIENT_ID").ok()
        .or_else(|| option_env!("LOCALMUSIC_DISCORD_CLIENT_ID").map(str::to_owned))
        .or_else(|| Some(DEFAULT_CLIENT_ID.to_owned()))
        .map(|s| s.trim().to_owned())
        .filter(|s| !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit()))
}

fn https(url: &Option<String>) -> Option<String> {
    url.as_deref().filter(|u| u.starts_with("https://") && u.len() <= 256).map(str::to_owned)
}

/// Discord requires 2..=128 characters for text fields.
fn text(value: &str, fallback: &str) -> String {
    let value = value.trim();
    let value = if value.is_empty() { fallback } else { value };
    let mut out: String = value.chars().take(128).collect();
    while out.chars().count() < 2 { out.push(' '); }
    out
}

impl Presence {
    pub fn new() -> Self {
        let (sender, receiver) = mpsc::channel();
        let disabled = matches!(std::env::var("LOCALMUSIC_DISCORD").as_deref(), Ok("0" | "off" | "false"));
        match client_id().filter(|_| !disabled) {
            Some(id) => { std::thread::Builder::new().name("discord-presence".into()).spawn(move || worker(id, receiver)).ok(); }
            None => drop(receiver), // Sends fail silently; presence is simply off.
        }
        Self {
            sender: Mutex::new(sender), seq: AtomicU64::new(0), covers: Default::default(),
            http: reqwest::Client::builder().timeout(Duration::from_secs(6)).user_agent("LocalMusic/0.2").build().unwrap_or_default(),
            lookup: !matches!(std::env::var("LOCALMUSIC_DISCORD_COVER_LOOKUP").as_deref(), Ok("0" | "off" | "false")),
        }
    }

    pub async fn update(&self, playback: Option<Playback>) {
        // Sequence numbers keep the newest report even if an older cover lookup finishes later.
        let seq = self.seq.fetch_add(1, Ordering::SeqCst) + 1;
        let cover = match &playback { Some(p) if p.playing => self.cover(p).await, _ => None };
        let _ = self.sender.lock().unwrap().send(Update { seq, playback, cover });
    }

    async fn cover(&self, p: &Playback) -> Option<String> {
        if let Some(url) = https(&p.artwork_url) { return Some(url); }
        if !self.lookup || p.title.trim().is_empty() { return None; }
        let key = format!("{}\u{0}{}", p.artist.to_lowercase(), p.title.to_lowercase());
        if let Some(hit) = self.covers.lock().await.get(&key) { return hit.clone(); }
        let found = self.itunes(p).await;
        // Network errors are not cached so the next play can retry; misses are.
        if let Ok(found) = &found { self.covers.lock().await.insert(key, found.clone()); }
        found.ok().flatten()
    }

    /// Looks the song up in the public iTunes Search API (no key needed) for album art.
    async fn itunes(&self, p: &Playback) -> Result<Option<String>, reqwest::Error> {
        let term = format!("{} {}", p.artist, p.title);
        let body: serde_json::Value = self.http.get("https://itunes.apple.com/search")
            .query(&[("term", term.trim()), ("media", "music"), ("entity", "song"), ("limit", "5")])
            .send().await?.error_for_status()?.json().await?;
        let results = body["results"].as_array().cloned().unwrap_or_default();
        let wanted_artist = p.artist.to_lowercase();
        // Prefer a result by the same artist; otherwise trust the top hit only when the artist is unknown.
        let pick = results.iter().find(|r| !wanted_artist.is_empty() && r["artistName"].as_str()
                .is_some_and(|a| { let a = a.to_lowercase(); a.contains(&wanted_artist) || wanted_artist.contains(&a) }))
            .or_else(|| if wanted_artist.is_empty() { results.first() } else { None });
        Ok(pick.and_then(|r| r["artworkUrl100"].as_str()).map(|u| u.replace("100x100bb", "512x512bb")))
    }
}

/// What is currently shown, to skip updates Discord would render identically.
#[derive(PartialEq, Clone)]
struct Shown { track_id: i64, start: i64, cover: Option<String>, title: String, artist: String, album: String }

fn now_ms() -> i64 { SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_millis() as i64).unwrap_or(0) }

fn worker(id: String, receiver: mpsc::Receiver<Update>) {
    const MIN_GAP: Duration = Duration::from_millis(4100); // 5 updates / 20 s
    const RETRY: Duration = Duration::from_secs(15);
    let debug = std::env::var_os("LOCALMUSIC_DISCORD_DEBUG").is_some();
    let mut client: Option<DiscordIpcClient> = None;
    let mut next_connect = Instant::now();
    let mut last_send = Instant::now() - MIN_GAP;
    let mut latest_seq = 0;
    let mut wanted: Option<(Shown, Playback)> = None; // None = nothing playing
    let mut shown: Option<Option<Shown>> = None; // None = unknown (fresh connection)

    loop {
        // Wait for news, but wake up periodically to (re)connect and flush rate-limited updates.
        let wait = if shown.as_ref().map(|s| s.as_ref()) != Some(wanted.as_ref().map(|w| &w.0)) {
            MIN_GAP.saturating_sub(last_send.elapsed()).max(Duration::from_millis(250))
        } else { RETRY };
        match receiver.recv_timeout(wait) {
            Ok(first) => {
                for update in std::iter::once(first).chain(receiver.try_iter()) {
                    if update.seq < latest_seq { continue; }
                    latest_seq = update.seq;
                    wanted = update.playback.filter(|p| p.playing).map(|p| {
                        let start = now_ms() - (p.position.max(0.0) * 1000.0) as i64;
                        // Keep the old start when it only drifted (periodic state reports), so Discord isn't spammed.
                        let start = match &wanted { Some((s, _)) if s.track_id == p.track_id && (s.start - start).abs() < 2500 => s.start, _ => start };
                        (Shown { track_id: p.track_id, start, cover: update.cover, title: p.title.clone(), artist: p.artist.clone(), album: p.album.clone() }, p)
                    });
                }
            }
            Err(mpsc::RecvTimeoutError::Timeout) => {}
            Err(mpsc::RecvTimeoutError::Disconnected) => break,
        }

        if client.is_none() {
            if Instant::now() < next_connect { continue; }
            let mut c = DiscordIpcClient::new(&id);
            if c.connect().is_ok() { client = Some(c); shown = None; } else { next_connect = Instant::now() + RETRY; continue; }
        }
        let target = wanted.as_ref().map(|w| w.0.clone());
        if shown.as_ref() == Some(&target) || last_send.elapsed() < MIN_GAP { continue; }

        let c = client.as_mut().unwrap();
        let result = match &wanted {
            None => c.clear_activity(),
            Some((s, p)) => c.set_activity(activity(s, p)),
        };
        last_send = Instant::now();
        // Read Discord's reply so it doesn't pile up in the socket; it also reports rejected payloads.
        let result = result.and_then(|()| c.recv()).map(|(_, reply)| {
            if debug { eprintln!("[discord] {reply}"); }
            if reply["evt"] == "ERROR" { eprintln!("[discord] activity rejected: {}", reply["data"]["message"]); }
        });
        match result {
            Ok(()) => shown = Some(target),
            Err(_) => { let _ = c.close(); client = None; shown = None; next_connect = Instant::now() + Duration::from_secs(2); }
        }
    }
    if let Some(mut c) = client { let _ = c.clear_activity(); let _ = c.close(); }
}

fn activity<'a>(s: &'a Shown, p: &'a Playback) -> Activity<'a> {
    let title = text(&s.title, "Unknown song");
    let artist = text(&s.artist, "Unknown artist");
    let mut timestamps = Timestamps::new().start(s.start);
    if p.duration > 1.0 { timestamps = timestamps.end(s.start + (p.duration * 1000.0) as i64); }
    let mut assets = Assets::new();
    if let Some(cover) = &s.cover { assets = assets.large_image(cover.as_str()); }
    if !s.album.trim().is_empty() { assets = assets.large_text(text(&s.album, "")); }
    let mut activity = Activity::new()
        .activity_type(ActivityType::Listening)
        .status_display_type(StatusDisplayType::Name)
        .details(title)
        .state(artist)
        .timestamps(timestamps)
        .assets(assets);
    if let Some(url) = https(&p.source_url) {
        let label = if url.contains("soundcloud.com") { "Listen on SoundCloud" }
            else if url.contains("spotify.com") { "Open on Spotify" }
            else if url.contains("youtu") { "Listen on YouTube" } else { "Open source" };
        activity = activity.buttons(vec![Button::new(label, url)]);
    }
    activity
}
