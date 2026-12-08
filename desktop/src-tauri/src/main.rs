#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod discord;

use base64::Engine;
use serde_json::{json, Value};
use std::{collections::HashMap, path::PathBuf, sync::{Arc, atomic::{AtomicBool, AtomicU64, Ordering}}, time::Duration};
use tauri::{Emitter, Manager};
use tokio::{io::{AsyncBufReadExt, AsyncWriteExt, BufReader}, net::{TcpStream, tcp::OwnedWriteHalf}, process::{Child, Command}, sync::{Mutex, oneshot}, time::timeout};

type Pending = HashMap<u64, oneshot::Sender<Result<Value, Value>>>;

fn failure(code: &str, message: impl Into<String>) -> Value { json!({"code": code, "message": message.into()}) }
struct Session {
    writer: Mutex<OwnedWriteHalf>, pending: Mutex<Pending>, next: AtomicU64,
    child: Mutex<Child>, alive: AtomicBool, data_directory: Mutex<PathBuf>,
    // Held open for the session: when this process dies the pipe closes and the engine exits.
    _lifeline: Option<tokio::process::ChildStdin>,
}
#[derive(Default)]
struct Backend { session: Mutex<Option<Arc<Session>>> }

fn executable() -> Result<PathBuf, String> {
    if let Some(path) = std::env::var_os("LOCALMUSIC_BACKEND") { return Ok(path.into()); }
    let suffix = if cfg!(windows) { ".exe" } else { "" };
    if cfg!(debug_assertions) {
        return Ok(PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("binaries")
            .join(format!("localmusic-backend-{}{suffix}", env!("LOCALMUSIC_TARGET"))));
    }
    let parent = std::env::current_exe().map_err(|e| e.to_string())?.parent().ok_or("Missing executable directory")?.to_path_buf();
    Ok(parent.join(format!("localmusic-backend{suffix}")))
}

impl Session {
    async fn request(&self, method: &str, params: Value) -> Result<Value, Value> {
        if !self.alive.load(Ordering::Relaxed) { return Err(failure("engine_stopped", "The music engine stopped. Reconnect to continue.")); }
        let id = self.next.fetch_add(1, Ordering::Relaxed);
        let (send, receive) = oneshot::channel();
        self.pending.lock().await.insert(id, send);
        let mut line = serde_json::to_vec(&json!({"id":id,"method":method,"params":params})).map_err(|e|failure("internal_error", e.to_string()))?;
        line.push(b'\n');
        if let Err(e) = self.writer.lock().await.write_all(&line).await {
            self.pending.lock().await.remove(&id); return Err(failure("engine_disconnected", e.to_string()));
        }
        let result = timeout(Duration::from_secs(30), receive).await;
        self.pending.lock().await.remove(&id);
        result.map_err(|_| failure("timeout", "The music engine did not respond in time"))?.map_err(|_| failure("engine_disconnected", "The music engine disconnected"))?
    }

    async fn start(app: tauri::AppHandle) -> Result<Arc<Self>, String> {
        let path = executable()?;
        let mut command = Command::new(&path);
        command.arg("--exit-with-stdin").stdin(std::process::Stdio::piped()).stdout(std::process::Stdio::piped()).stderr(std::process::Stdio::piped()).kill_on_drop(true);
        if let Some(directory) = std::env::var_os("LOCALMUSIC_DATA_DIR") { command.arg("--data-dir").arg(directory); }
        if std::env::var_os("LOCALMUSIC_SILENT_OUTPUT").is_some() { command.arg("--silent-output"); }
        #[cfg(windows)]
        command.creation_flags(0x08000000); // No terminal window for the sidecar.
        let mut child = command.spawn().map_err(|e| format!("Could not start the music engine at {}: {e}", path.display()))?;
        let lifeline = child.stdin.take();
        let mut stdout = BufReader::new(child.stdout.take().ok_or("Missing backend stdout")?).lines();
        let diagnostics = Arc::new(Mutex::new(String::new()));
        let errors = diagnostics.clone();
        let mut stderr = BufReader::new(child.stderr.take().ok_or("Missing backend stderr")?).lines();
        tauri::async_runtime::spawn(async move {
            while let Ok(Some(line)) = stderr.next_line().await {
                let mut text = errors.lock().await;
                *text = line.chars().take(4000).collect();
            }
        });
        let line = timeout(Duration::from_secs(15), stdout.next_line()).await.map_err(|_| "Music engine startup timed out")?
            .map_err(|e|e.to_string())?;
        let Some(line) = line else {
            let _ = child.wait().await;
            return Err(format!("Music engine could not start: {}. If a standalone backend is running, close it first.", diagnostics.lock().await));
        };
        let ready: Value = serde_json::from_str(&line).map_err(|e|format!("Invalid engine startup response: {e}"))?;
        let port = ready["port"].as_u64().filter(|p| *p > 0 && *p <= 65535).ok_or("Invalid backend port")? as u16;
        let token = ready["token"].as_str().ok_or("Missing backend token")?;
        let stream = TcpStream::connect((std::net::Ipv4Addr::LOCALHOST, port)).await.map_err(|e|e.to_string())?;
        stream.set_nodelay(true).map_err(|e|e.to_string())?;
        let (reader, mut writer) = stream.into_split();
        let mut reader = BufReader::new(reader).lines();
        writer.write_all(format!("{}\n",json!({"id":0,"token":token,"method":"events.subscribe"})).as_bytes()).await.map_err(|e|e.to_string())?;
        let auth: Value = serde_json::from_str(&timeout(Duration::from_secs(5), reader.next_line()).await.map_err(|_|"Authentication timed out")?
            .map_err(|e|e.to_string())?.ok_or("Engine disconnected during authentication")?).map_err(|e|e.to_string())?;
        if auth.get("error").is_some() { return Err("Music engine authentication failed".into()); }
        let session = Arc::new(Self { writer: Mutex::new(writer), pending: Mutex::new(HashMap::new()), next: AtomicU64::new(1),
            child: Mutex::new(child), alive: AtomicBool::new(true), data_directory: Mutex::new(PathBuf::new()), _lifeline: lifeline });
        let current = session.clone();
        tauri::async_runtime::spawn(async move {
            while let Ok(Some(line)) = reader.next_line().await {
                if line.len() > 8*1024*1024 { break; }
                let Ok(message) = serde_json::from_str::<Value>(&line) else { continue };
                if let Some(id) = message["id"].as_u64() {
                    if let Some(reply) = current.pending.lock().await.remove(&id) {
                        let result = if let Some(error) = message.get("error") {
                            Err(failure(error["code"].as_str().unwrap_or("engine_error"), error["message"].as_str().unwrap_or("Music engine error")))
                        } else { Ok(message["result"].clone()) };
                        let _ = reply.send(result);
                    }
                } else if message["event"].is_string() { let _ = app.emit("backend-event", message); }
            }
            current.alive.store(false, Ordering::Relaxed);
            for (_,reply) in current.pending.lock().await.drain() { let _ = reply.send(Err(failure("engine_disconnected", "Music engine disconnected"))); }
            let _ = app.emit("backend-event", json!({"event":"backend.disconnected","data":{}}));
        });
        // Drain stdout without retaining the secret startup line.
        tauri::async_runtime::spawn(async move { while let Ok(Some(_)) = stdout.next_line().await {} });
        let info = session.request("system.info", json!({})).await.map_err(|e| e["message"].as_str().unwrap_or("system.info failed").to_owned())?;
        *session.data_directory.lock().await = PathBuf::from(info["dataDirectory"].as_str().ok_or("Missing data directory")?);
        Ok(session)
    }
    async fn stop(&self) {
        let _ = timeout(Duration::from_secs(2), self.request("system.shutdown",json!({}))).await;
        let mut child = self.child.lock().await;
        if timeout(Duration::from_secs(3),child.wait()).await.is_err() { let _ = child.kill().await; let _ = child.wait().await; }
        self.alive.store(false, Ordering::Relaxed);
    }
}

impl Backend {
    async fn get(&self, app: tauri::AppHandle) -> Result<Arc<Session>, String> {
        let mut current = self.session.lock().await;
        if let Some(session) = current.as_ref() {
            if session.alive.load(Ordering::Relaxed) { return Ok(session.clone()); }
        }
        if let Some(old) = current.take() { old.stop().await; }
        let session = Session::start(app).await?;
        *current = Some(session.clone()); Ok(session)
    }
}

#[tauri::command]
async fn backend_request(app: tauri::AppHandle, state: tauri::State<'_,Backend>, method: String, params: Value) -> Result<Value,Value> {
    const METHODS: &[&str] = &["system.info","library.scan","library.list","library.track","library.like","library.update","library.remove","library.albums","library.artists","library.artwork", "playlists.list","playlists.create","playlists.get","playlists.rename","playlists.delete","playlists.setTracks", "player.state","queue.set","queue.append","queue.remove","queue.move","player.play","player.pause","player.stop","player.seek","player.volume","player.next","player.previous","player.shuffle","player.repeat", "imports.add","imports.confirm","imports.search","imports.confirmCollection","imports.searchItem","tools.check","tools.update","jobs.get","jobs.list","jobs.cancel","jobs.retry","jobs.clear","settings.get","settings.set","analysis.enable","analysis.state"];
    if !METHODS.contains(&method.as_str()) || !params.is_object() { return Err(failure("unsupported", "Unsupported request")); }
    state.get(app).await.map_err(|e| failure("engine_unavailable", e))?.request(&method, params).await
}

/// Opens a GitHub release page in the default browser. Only release pages: the renderer cannot open arbitrary URLs.
#[tauri::command]
fn open_release(url: String) -> Result<(), String> {
    let valid = url.starts_with("https://github.com/") && url.contains("/releases") && !url.chars().any(|c| c.is_whitespace() || c == '"' || c == '\'' || c == '&' || c == '|' || c == '^');
    if !valid { return Err("Only GitHub release pages can be opened".into()); }
    #[cfg(target_os = "windows")] let mut command = { let mut c = std::process::Command::new("explorer.exe"); c.arg(&url); c };
    #[cfg(target_os = "macos")] let mut command = { let mut c = std::process::Command::new("open"); c.arg(&url); c };
    #[cfg(all(unix, not(target_os = "macos")))] let mut command = { let mut c = std::process::Command::new("xdg-open"); c.arg(&url); c };
    command.spawn().map(|_| ()).map_err(|e| format!("Could not open the browser: {e}"))
}

#[tauri::command]
async fn artwork_data(app: tauri::AppHandle, state: tauri::State<'_,Backend>, path: String) -> Result<String,String> {
    let session = state.get(app).await?;
    let root = session.data_directory.lock().await.join("artwork").canonicalize().map_err(|e|e.to_string())?;
    let file = PathBuf::from(path).canonicalize().map_err(|e|e.to_string())?;
    if !file.starts_with(root) || file.extension().and_then(|e|e.to_str()) != Some("png") { return Err("Invalid artwork path".into()); }
    let bytes = std::fs::read(file).map_err(|e|e.to_string())?;
    if bytes.len() > 8*1024*1024 { return Err("Artwork exceeds 8 MiB".into()); }
    Ok(format!("data:image/png;base64,{}",base64::engine::general_purpose::STANDARD.encode(bytes)))
}

#[tauri::command]
async fn discord_presence(presence: tauri::State<'_, discord::Presence>, playback: Option<discord::Playback>) -> Result<(), ()> {
    presence.update(playback).await;
    Ok(())
}

fn main() {
    let exiting = Arc::new(AtomicBool::new(false));
    let app = tauri::Builder::default().plugin(tauri_plugin_dialog::init()).manage(Backend::default()).manage(discord::Presence::new())
        .invoke_handler(tauri::generate_handler![backend_request,artwork_data,discord_presence,open_release])
        .build(tauri::generate_context!()).expect("Could not create the desktop window");
    app.run(move |app,event| {
        if let tauri::RunEvent::ExitRequested { api, .. } = event {
            if exiting.swap(true,Ordering::SeqCst) { return; }
            api.prevent_exit();
            let app = app.clone();
            tauri::async_runtime::spawn(async move {
                let state = app.state::<Backend>();
                if let Some(session) = state.session.lock().await.take() { session.stop().await; }
                app.exit(0);
            });
        }
    });
}
