use serde_json::json;
use std::io::Read;
use std::process::{Child, Command, Stdio};
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

const SAMPLE_RATE: u32 = 200;
const SAMPLE_CHUNK: usize = 20;
const EMIT_INTERVAL_MS: u64 = 110;
const SAMPLE_DEVICE: &str = "@DEFAULT_MONITOR@";

static LEVEL: AtomicU32 = AtomicU32::new(0);
static HOLDERS: AtomicU32 = AtomicU32::new(0);
static CAPTURE_FAILED: AtomicBool = AtomicBool::new(false);
static CAPTURE: Mutex<Option<Child>> = Mutex::new(None);

pub struct AudioGuard;

impl Drop for AudioGuard {
    fn drop(&mut self) {
        if HOLDERS.fetch_sub(1, Ordering::SeqCst) <= 1 {
            LEVEL.store(0, Ordering::Relaxed);
            if let Ok(mut slot) = CAPTURE.lock() {
                if let Some(child) = slot.as_mut() {
                    let _ = child.kill();
                    let _ = child.wait();
                }
                *slot = None;
            }
            super::events::emit_event(&json!({ "type": "instance-audio", "level": 0 }));
        }
    }
}

pub fn acquire() -> AudioGuard {
    if HOLDERS.fetch_add(1, Ordering::SeqCst) == 0 {
        start_capture();
    }
    AudioGuard
}

fn start_capture() {
    if !cfg!(target_os = "linux") || CAPTURE_FAILED.load(Ordering::Relaxed) {
        return;
    }
    let spawned = Command::new("parec")
        .args([
            "--format=u8",
            "--rate=200",
            "--channels=1",
            "-d",
            SAMPLE_DEVICE,
        ])
        .stdin(Stdio::null())
        .stderr(Stdio::null())
        .stdout(Stdio::piped())
        .spawn();
    let mut child = match spawned {
        Ok(child) => child,
        Err(_) => {
            CAPTURE_FAILED.store(true, Ordering::Relaxed);
            return;
        }
    };
    let stream = child.stdout.take();
    *CAPTURE.lock().unwrap_or_else(|poison| poison.into_inner()) = Some(child);
    if let Some(stream) = stream {
        let _ = std::thread::Builder::new()
            .name("instance-audio".into())
            .spawn(move || pump(stream));
    }
}

fn pump<R: Read>(mut stream: R) {
    let mut chunk = [0u8; SAMPLE_CHUNK];
    let mut smoothed = 0.0f32;
    let mut last_emit = Instant::now() - Duration::from_millis(EMIT_INTERVAL_MS);
    loop {
        if stream.read_exact(&mut chunk).is_err() {
            break;
        }
        let peak = chunk
            .iter()
            .map(|byte| ((*byte as i32) - 128).unsigned_abs())
            .max()
            .unwrap_or(0) as f32
            / 128.0;
        let boosted = (peak * 1.8).min(1.0);
        smoothed = if boosted > smoothed {
            smoothed + (boosted - smoothed) * 0.55
        } else {
            smoothed * 0.86 + boosted * 0.14
        };
        if last_emit.elapsed() >= Duration::from_millis(EMIT_INTERVAL_MS) {
            last_emit = Instant::now();
            let level = (smoothed * 100.0).round() as u32;
            LEVEL.store(level, Ordering::Relaxed);
            super::events::emit_event(&json!({ "type": "instance-audio", "level": level }));
        }
    }
}

pub fn current_level() -> u32 {
    LEVEL.load(Ordering::Relaxed)
}

const _SAMPLE_RATE_CHECK: () = {
    let _ = SAMPLE_RATE;
    ()
};
