// Реальный бенчмарк: временный суперплоский мир, встроенный java-агент телеметрии,
// автозапуск через quickPlay, живая статистика, история и сравнение прогонов.
use serde_json::{json, Map, Value};
use std::fs::{self, File};
use std::io::Write as IoWrite;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Instant, SystemTime, UNIX_EPOCH};

use super::config::ConfigStore;
use super::instances::{InstanceInfo, InstanceStore};
use super::launcher;
use super::metrics;
use super::operations;
use super::state::launcher_roots;

const AGENT_JAR: &[u8] = include_bytes!("nivora-telemetry-agent.jar");
const WORLD_NAME: &str = "Nivora Benchmark";
const DEFAULT_SECS: u64 = 120;
const HISTORY_LIMIT: usize = 30;

/// DataVersion известных релизов; для неизвестных версий мир не создаём
const DATA_VERSIONS: &[(&str, i64)] = &[
    ("1.13", 1519),
    ("1.13.1", 1519),
    ("1.13.2", 1631),
    ("1.14", 1952),
    ("1.14.1", 1957),
    ("1.14.2", 1963),
    ("1.14.3", 1968),
    ("1.14.4", 1976),
    ("1.15", 2225),
    ("1.15.1", 2227),
    ("1.15.2", 2230),
    ("1.16", 2566),
    ("1.16.1", 2567),
    ("1.16.2", 2578),
    ("1.16.3", 2580),
    ("1.16.4", 2584),
    ("1.16.5", 2586),
    ("1.17", 2724),
    ("1.17.1", 2730),
    ("1.18", 2860),
    ("1.18.1", 2865),
    ("1.18.2", 2975),
    ("1.19", 3105),
    ("1.19.1", 3117),
    ("1.19.2", 3120),
    ("1.19.3", 3218),
    ("1.19.4", 3337),
    ("1.20", 3463),
    ("1.20.1", 3465),
    ("1.20.2", 3578),
    ("1.20.3", 3698),
    ("1.20.4", 3700),
    ("1.20.5", 3837),
    ("1.20.6", 3839),
    ("1.21", 3953),
    ("1.21.1", 3955),
    ("1.21.2", 4080),
    ("1.21.3", 4082),
    ("1.21.4", 4189),
    ("1.21.5", 4325),
    ("1.21.6", 4435),
    ("1.21.7", 4438),
    ("1.21.8", 4440),
    ("1.21.9", 4554),
    ("1.21.10", 4556),
    ("1.21.11", 4671),
    ("26.1", 4786),
    ("26.1.1", 4788),
    ("26.1.2", 4790),
    ("26.2", 4903),
    ("26.3", 5023),
];

#[derive(Default, Clone)]
struct Live {
    fps: f64,
    fav: f64,
    cpu: f64,
    rss: f64,
    gpu: f64,
    heap: f64,
    loader: String,
    samples: Vec<[f64; 2]>,
    summary: Option<Value>,
}

struct BenchState {
    run_id: String,
    instance: String,
    version: String,
    op_id: String,
    started_at: f64,
    stage: String,
    detail: String,
    autojoin: bool,
    secs: u64,
    live: Arc<Mutex<Live>>,
    cancel: Arc<AtomicBool>,
    result: Option<Value>,
    error: Option<String>,
}

fn state_cell() -> &'static Mutex<Option<BenchState>> {
    static CELL: std::sync::OnceLock<Mutex<Option<BenchState>>> = std::sync::OnceLock::new();
    CELL.get_or_init(|| Mutex::new(None))
}

fn with_state(update: impl FnOnce(&mut BenchState)) {
    if let Ok(mut guard) = state_cell().lock() {
        if let Some(state) = guard.as_mut() {
            update(state);
        }
    }
}

fn epoch_millis() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|value| value.as_millis() as u64)
        .unwrap_or(0)
}

pub fn benchmark_run(request: &Value) -> Result<Value, String> {
    let instance_name = request
        .get("name")
        .and_then(Value::as_str)
        .unwrap_or("")
        .trim()
        .to_owned();
    if instance_name.is_empty() {
        return Err("Не указан экземпляр".to_owned());
    }
    {
        let guard = state_cell()
            .lock()
            .map_err(|_| "Состояние бенчмарка недоступно".to_owned())?;
        if guard.is_some() {
            return Err("Бенчмарк уже идёт, дождитесь завершения".to_owned());
        }
    }
    let config = ConfigStore::load().map_err(|error| format!("Настройки недоступны: {error}"))?;
    let store =
        InstanceStore::new(&config).map_err(|error| format!("Экземпляры недоступны: {error}"))?;
    let info: InstanceInfo = store
        .get(&instance_name)
        .map_err(|error| format!("Экземпляр не найден: {error}"))?;
    if info.running {
        return Err("Экземпляр уже запущен, сначала закройте игру".to_owned());
    }
    if info.game_edition == "bedrock" {
        return Err("Бедрок-экземпляры бенчмарк пока не измеряет".to_owned());
    }
    let version_id = info.version_id.clone();
    let instance_path = info.path.clone();
    let data_version = data_version_for(&version_id);
    let autojoin = data_version.is_some() && supports_quick_play(&version_id);
    let secs = request
        .get("secs")
        .and_then(Value::as_u64)
        .unwrap_or(DEFAULT_SECS)
        .clamp(30, 300);
    let run_id = format!("bench-{}", epoch_millis());
    let op_id = format!("benchmark-{run_id}");
    let roots = launcher_roots();
    let bench_dir = roots.config_home.join("nivora-benchmark");
    fs::create_dir_all(&bench_dir)
        .map_err(|error| format!("Не удалось создать каталог бенчмарка: {error}"))?;
    let agent_path = bench_dir.join("nivora-telemetry-agent.jar");
    let agent_size = fs::metadata(&agent_path)
        .map(|meta| meta.len())
        .unwrap_or(0);
    if agent_size != AGENT_JAR.len() as u64 {
        fs::write(&agent_path, AGENT_JAR)
            .map_err(|error| format!("Не удалось записать агент телеметрии: {error}"))?;
    }
    let jsonl_path = bench_dir.join(format!("{run_id}.jsonl"));
    let world_dir = instance_path.join("saves").join(WORLD_NAME);
    if autojoin {
        write_benchmark_world(&world_dir, &version_id, data_version.unwrap_or_default())
            .map_err(|error| format!("Не удалось создать тестовый мир: {error}"))?;
    }
    let live = Arc::new(Mutex::new(Live::default()));
    let cancel = Arc::new(AtomicBool::new(false));
    let state = BenchState {
        run_id: run_id.clone(),
        instance: instance_name.clone(),
        version: version_id.clone(),
        op_id: op_id.clone(),
        started_at: epoch_millis() as f64 / 1000.0,
        stage: "Подготовка".to_owned(),
        detail: if autojoin {
            "Тестовый мир готов, запускаю игру".to_owned()
        } else {
            "Запускаю игру (автовход недоступен для этой версии)".to_owned()
        },
        autojoin,
        secs,
        live: live.clone(),
        cancel: cancel.clone(),
        result: None,
        error: None,
    };
    *state_cell()
        .lock()
        .map_err(|_| "Состояние бенчмарка недоступно".to_owned())? = Some(state);
    let thread_live = live.clone();
    let thread_cancel = cancel.clone();
    let thread_jsonl = jsonl_path.clone();
    let thread_instance = instance_name.clone();
    let thread_version = version_id.clone();
    let thread_op = op_id.clone();
    let thread_agent = agent_path.clone();
    let thread_jsonl_out = jsonl_path.clone();
    let thread_world = world_dir.clone();
    let thread_instance_path = instance_path.clone();
    let thread_autojoin = autojoin;
    let thread_secs = secs;
    let thread_bench = bench_dir.clone();
    std::thread::spawn(move || {
        let sampler_live = thread_live.clone();
        let sampler_cancel = thread_cancel.clone();
        let sampler_jsonl = thread_jsonl.clone();
        let sampler = std::thread::spawn(move || {
            sample_loop(&sampler_jsonl, &sampler_live, &sampler_cancel);
        });
        with_state(|state| {
            state.stage = "Запуск".to_owned();
            state.detail = "Игра открывается".to_owned();
        });
        let mut request_map = Map::new();
        request_map.insert("name".into(), json!(thread_instance));
        request_map.insert("operation_id".into(), json!(thread_op));
        request_map.insert(
            "benchmark_jvm_args".into(),
            json!([format!(
                "-javaagent:{}=out={},secs={}",
                thread_agent.display(),
                thread_jsonl_out.display(),
                thread_secs
            )]),
        );
        if thread_autojoin {
            request_map.insert("world".into(), json!(WORLD_NAME));
        }
        let launch = launcher::launch_instance(&Value::Object(request_map));
        let _ = sampler.join();
        with_state(|state| {
            state.stage = "Обработка".to_owned();
            state.detail = "Собираю статистику".to_owned();
        });
        let finish = build_result(
            &launch,
            &thread_live,
            &thread_instance,
            &thread_version,
            &thread_world,
            &thread_instance_path,
            &thread_jsonl_out,
            &thread_bench,
            thread_autojoin,
            thread_secs,
        );
        with_state(|state| match finish {
            Ok(value) => {
                state.result = Some(value);
                state.stage = "Готово".to_owned();
                state.detail = String::new();
            }
            Err(error) => {
                state.error = Some(error);
                state.stage = "Ошибка".to_owned();
                state.detail = String::new();
            }
        });
    });
    Ok(json!({
        "started": true,
        "run_id": run_id,
        "autojoin": autojoin,
        "secs": secs,
    }))
}

fn data_version_for(version_id: &str) -> Option<i64> {
    DATA_VERSIONS
        .iter()
        .find(|(id, _)| *id == version_id)
        .map(|(_, value)| *value)
}

fn supports_quick_play(version_id: &str) -> bool {
    let mut parts = version_id.split('.');
    let first = parts
        .next()
        .and_then(|value| value.parse::<u32>().ok())
        .unwrap_or(0);
    if first >= 20 {
        // новая схема версий (26.1+) сразу поддерживает quickPlay
        return true;
    }
    if first == 1 {
        let minor = parts
            .next()
            .and_then(|value| value.parse::<u32>().ok())
            .unwrap_or(0);
        return minor >= 20;
    }
    false
}

fn sample_loop(jsonl_path: &Path, live: &Arc<Mutex<Live>>, cancel: &Arc<AtomicBool>) {
    let started = Instant::now();
    let mut done_bytes: usize = 0;
    let mut pid: i32 = 0;
    let mut last_pid_scan = Instant::now() - std::time::Duration::from_secs(5);
    loop {
        if cancel.load(Ordering::Relaxed) {
            break;
        }
        if let Ok(text) = fs::read_to_string(jsonl_path) {
            if text.len() > done_bytes {
                let fresh = &text[done_bytes.min(text.len())..];
                done_bytes = text.len();
                for line in fresh.lines() {
                    if line.trim().is_empty() {
                        continue;
                    }
                    if let Ok(value) = serde_json::from_str::<Value>(line) {
                        let mut guard = live.lock().unwrap_or_else(|poison| poison.into_inner());
                        if value.get("end").is_some() {
                            if let Some(summary) = value.get("summary").cloned() {
                                guard.summary = Some(summary);
                            }
                            guard.loader = value
                                .get("loader")
                                .and_then(Value::as_str)
                                .unwrap_or("vanilla")
                                .to_owned();
                        } else {
                            let t = value.get("t").and_then(Value::as_f64).unwrap_or(0.0);
                            let fps = value.get("fps").and_then(Value::as_f64).unwrap_or(0.0);
                            guard.fps = fps;
                            if let Some(fav) = value.get("fav").and_then(Value::as_f64) {
                                if fav > 0.0 {
                                    guard.fav = fav;
                                }
                            }
                            if let Some(heap) = value.get("heap").and_then(Value::as_f64) {
                                if heap > 0.0 {
                                    guard.heap = heap;
                                }
                            }
                            if let Some(cpu) = value.get("cpu").and_then(Value::as_f64) {
                                if cpu >= 0.0 && cpu > guard.cpu {
                                    guard.cpu = cpu;
                                }
                            }
                            if guard.samples.len() < 2000 {
                                guard.samples.push([t, fps]);
                            }
                        }
                    }
                }
            }
        }
        if last_pid_scan.elapsed() > std::time::Duration::from_secs(2) {
            last_pid_scan = Instant::now();
            if pid <= 0 {
                pid = find_game_pid();
            }
            if pid > 0 {
                if let Some((cpu, rss)) = metrics::process_sample(pid) {
                    let mut guard = live.lock().unwrap_or_else(|poison| poison.into_inner());
                    guard.rss = rss as f64;
                    if cpu > guard.cpu {
                        guard.cpu = cpu;
                    }
                }
                let gpu = metrics::gpu_process_sample(pid);
                if let Some(util) = gpu.get("util_percent").and_then(Value::as_f64) {
                    if util >= 0.0 {
                        let mut guard = live.lock().unwrap_or_else(|poison| poison.into_inner());
                        guard.gpu = util;
                    }
                }
            }
        }
        // подстраховка: если агент молчит дольше минуты после таймаута — выходим
        if started.elapsed() > std::time::Duration::from_secs(3600) {
            break;
        }
        std::thread::sleep(std::time::Duration::from_millis(500));
    }
}

fn find_game_pid() -> i32 {
    #[cfg(unix)]
    {
        let entries = match fs::read_dir("/proc") {
            Ok(value) => value,
            Err(_) => return 0,
        };
        let mut best: (i32, u64) = (0, 0);
        for entry in entries.flatten() {
            let name = entry.file_name().to_string_lossy().to_string();
            let Ok(pid) = name.parse::<i32>() else {
                continue;
            };
            let cmdline = fs::read_to_string(entry.path().join("cmdline")).unwrap_or_default();
            if cmdline.contains("nivora-telemetry-agent") {
                let mtime = fs::metadata(entry.path())
                    .and_then(|meta| meta.modified())
                    .ok()
                    .and_then(|time| time.duration_since(UNIX_EPOCH).ok())
                    .map(|value| value.as_millis() as u64)
                    .unwrap_or(0);
                if mtime >= best.1 {
                    best = (pid, mtime);
                }
            }
        }
        best.0
    }
    #[cfg(windows)]
    {
        let output = std::process::Command::new("powershell")
            .args([
                "-NoProfile",
                "-Command",
                "Get-CimInstance Win32_Process -Filter \"Name like '%java%'\" | Where-Object { $_.CommandLine -like '*nivora-telemetry-agent*' } | Select-Object -First 1 -ExpandProperty ProcessId",
            ])
            .output();
        if let Ok(out) = output {
            let text = String::from_utf8_lossy(&out.stdout);
            if let Ok(pid) = text.trim().parse::<i32>() {
                return pid;
            }
        }
        0
    }
    #[cfg(not(any(unix, windows)))]
    {
        0
    }
}

#[allow(clippy::too_many_arguments)]
fn build_result(
    launch: &Result<Value, String>,
    live: &Arc<Mutex<Live>>,
    instance: &str,
    version: &str,
    world_dir: &Path,
    instance_path: &Path,
    jsonl_path: &Path,
    bench_dir: &Path,
    autojoin: bool,
    secs: u64,
) -> Result<Value, String> {
    let live_final = live
        .lock()
        .map(|guard| guard.clone())
        .map_err(|_| "Телеметрия недоступна".to_owned())?;
    let mut result = Map::new();
    result.insert("ok".into(), json!(true));
    result.insert("at".into(), json!(epoch_millis()));
    result.insert("instance".into(), json!(instance));
    result.insert("version".into(), json!(version));
    result.insert("secs".into(), json!(secs));
    result.insert("autojoin".into(), json!(autojoin));
    let mut summary = live_final.summary.clone().unwrap_or(Value::Null);
    let sample_count = live_final.samples.len();
    if summary.is_null() && sample_count > 0 {
        // агент не успел дописать сводку — собираем из живых сэмплов
        let fps: Vec<f64> = live_final.samples.iter().map(|item| item[1]).collect();
        let avg = fps.iter().sum::<f64>() / fps.len().max(1) as f64;
        let min = fps.iter().cloned().fold(f64::MAX, f64::min);
        summary = json!({
            "avg_fps": avg,
            "p1_low": min,
            "min_fps": min,
            "frames": 0,
            "heap_peak": live_final.heap as i64,
            "gc_count": 0,
            "gc_ms": 0,
            "cpu_avg": live_final.cpu,
            "threads_max": 0,
            "samples": sample_count,
            "seconds": secs,
        });
        result.insert(
            "degraded".into(),
            json!("агент не дописал сводку — статистика по живым сэмплам"),
        );
    }
    for key in [
        "avg_fps",
        "p1_low",
        "min_fps",
        "frames",
        "heap_peak",
        "gc_count",
        "gc_ms",
        "cpu_avg",
        "threads_max",
        "samples",
        "seconds",
    ] {
        if let Some(value) = summary.get(key) {
            result.insert(key.into(), value.clone());
        }
    }
    // дистанция рендера на момент прогона: автонастройка сверяет свежесть замера
    let run_distance = super::options_file::OptionsFile::read(&instance_path.join("options.txt"))
        .get("renderDistance")
        .and_then(|value| value.parse::<i64>().ok())
        .unwrap_or(0);
    if run_distance > 0 {
        result.insert("render_distance".into(), json!(run_distance));
    }
    result.insert("loader".into(), json!(live_final.loader));
    // внешние метрики процесса
    let rss_values: Vec<f64> = if live_final.rss > 0.0 {
        vec![live_final.rss]
    } else {
        Vec::new()
    };
    result.insert(
        "rss_mb".into(),
        json!(
            (rss_values.iter().sum::<f64>() / rss_values.len().max(1) as f64 / (1024.0 * 1024.0))
                .round() as i64
        ),
    );
    result.insert(
        "gpu_avg".into(),
        json!((live_final.gpu * 10.0).round() / 10.0),
    );
    // статистика загрузки из лога запуска
    let logs = launch
        .as_ref()
        .ok()
        .and_then(|value| value.get("logs"))
        .and_then(Value::as_array)
        .cloned()
        .unwrap_or_default();
    let mut load_ms: u64 = 0;
    let mut init_ms: u64 = 0;
    let mut mods_loaded: u64 = 0;
    let mut world_opened = false;
    for line in logs.iter().filter_map(Value::as_str) {
        if let Some(value) = extract_elapsed_ms(line) {
            load_ms = value;
        }
        if let Some(value) = extract_done_ms(line) {
            init_ms = value;
        }
        if let Some(value) = extract_mods(line) {
            mods_loaded = value;
        }
        if line.contains("Preparing spawn area") {
            world_opened = true;
        }
    }
    result.insert("load_ms".into(), json!(load_ms));
    result.insert("init_ms".into(), json!(init_ms));
    result.insert("mods_loaded".into(), json!(mods_loaded));
    result.insert("world_opened".into(), json!(world_opened));
    let avg_fps = result.get("avg_fps").and_then(Value::as_f64).unwrap_or(0.0);
    result.insert("verdict".into(), json!(verdict_for(avg_fps)));
    if !autojoin {
        let mut notes = Vec::new();
        if supports_quick_play(version) {
            notes.push(
                "автовход недоступен: DataVersion этой версии неизвестна, замер без мира"
                    .to_owned(),
            );
        } else {
            notes.push("автовход недоступен: версия ниже 1.20, замер без мира".to_owned());
        }
        result.insert("notes".into(), json!(notes));
    }
    // очистка
    if autojoin {
        let _ = fs::remove_dir_all(world_dir);
    }
    let _ = fs::remove_file(jsonl_path);
    // сохранение прогона
    save_run(bench_dir, &Value::Object(result.clone()))?;
    Ok(Value::Object(result))
}

fn save_run(bench_dir: &Path, result: &Value) -> Result<(), String> {
    let path = bench_dir.join(format!(
        "run-{}.json",
        result.get("at").and_then(Value::as_u64).unwrap_or_default()
    ));
    fs::write(
        &path,
        serde_json::to_string(result).map_err(|error| error.to_string())?,
    )
    .map_err(|error| format!("Не удалось сохранить прогон: {error}"))?;
    Ok(())
}

fn extract_elapsed_ms(line: &str) -> Option<u64> {
    let marker = "Time elapsed: ";
    let index = line.find(marker)?;
    let rest = &line[index + marker.len()..];
    let end = rest.find(" ms")?;
    rest[..end].trim().parse::<u64>().ok()
}

fn extract_done_ms(line: &str) -> Option<u64> {
    let index = line.find("Done (")?;
    let rest = &line[index + 6..];
    let end = rest.find("s)")?;
    let seconds: f64 = rest[..end].parse().ok()?;
    Some((seconds * 1000.0).round() as u64)
}

fn extract_mods(line: &str) -> Option<u64> {
    let marker = "Loading ";
    let index = line.find(marker)?;
    let rest = &line[index + marker.len()..];
    let end = rest.find(" mods")?;
    rest[..end].trim().parse::<u64>().ok()
}

fn verdict_for(avg_fps: f64) -> String {
    if avg_fps < 1.0 {
        "Прогон не дал кадров: проверьте лог запуска".to_owned()
    } else if avg_fps < 30.0 {
        "Ниже 30 FPS: сборка или настройки душат систему".to_owned()
    } else if avg_fps < 60.0 {
        "30-60 FPS: играбельно, но высокие настройки лучше снизить".to_owned()
    } else if avg_fps < 100.0 {
        "60+ FPS: комфортно для большинства сборок".to_owned()
    } else if avg_fps < 144.0 {
        "100+ FPS: запас для тяжёлых сборок".to_owned()
    } else {
        "Отличный результат: 144+ FPS".to_owned()
    }
}

pub fn benchmark_status(_request: &Value) -> Result<Value, String> {
    let guard = state_cell()
        .lock()
        .map_err(|_| "Состояние бенчмарка недоступно".to_owned())?;
    match guard.as_ref() {
        Some(state) => {
            let live = state
                .live
                .lock()
                .map(|value| value.clone())
                .unwrap_or_default();
            let running = state.result.is_none() && state.error.is_none();
            Ok(json!({
                "running": running,
                "run_id": state.run_id,
                "instance": state.instance,
                "version": state.version,
                "stage": state.stage,
                "detail": state.detail,
                "elapsed": epoch_millis() as f64 / 1000.0 - state.started_at,
                "secs": state.secs,
                "autojoin": state.autojoin,
                "fps": live.fps,
                "fav": live.fav,
                "cpu": live.cpu,
                "rss": live.rss / (1024.0 * 1024.0),
                "gpu": live.gpu,
                "heap": live.heap,
                "samples": live.samples.iter().rev().take(400).rev().cloned().collect::<Vec<_>>(),
                "result": state.result,
                "error": state.error,
            }))
        }
        None => Ok(json!({ "running": false })),
    }
}

pub fn benchmark_cancel() -> Result<Value, String> {
    let op = {
        let guard = state_cell()
            .lock()
            .map_err(|_| "Состояние бенчмарка недоступно".to_owned())?;
        guard.as_ref().map(|state| {
            (
                state.op_id.clone(),
                state.result.is_none() && state.error.is_none(),
            )
        })
    };
    match op {
        Some((op_id, active)) => {
            if active {
                let _ = operations::request_cancel(&op_id);
                with_state(|state| {
                    state.cancel.store(true, Ordering::Relaxed);
                    state.detail = "Останавливаю прогон".to_owned();
                });
            }
            Ok(json!({ "cancelled": true }))
        }
        None => Err("Бенчмарк не запущен".to_owned()),
    }
}

pub fn benchmark_history() -> Result<Value, String> {
    let bench_dir = launcher_roots().config_home.join("nivora-benchmark");
    let mut rows: Vec<(u64, Value)> = Vec::new();
    if let Ok(entries) = fs::read_dir(&bench_dir) {
        for entry in entries.flatten() {
            let name = entry.file_name().to_string_lossy().to_string();
            if !name.starts_with("run-") || !name.ends_with(".json") {
                continue;
            }
            let Ok(text) = fs::read_to_string(entry.path()) else {
                continue;
            };
            let Ok(value) = serde_json::from_str::<Value>(&text) else {
                continue;
            };
            let at = value.get("at").and_then(Value::as_u64).unwrap_or_default();
            rows.push((at, value));
        }
    }
    rows.sort_by(|left, right| right.0.cmp(&left.0));
    rows.truncate(HISTORY_LIMIT);
    Ok(json!(rows
        .into_iter()
        .map(|(_, value)| value)
        .collect::<Vec<_>>()))
}

/// последний прогон бенчмарка конкретного экземпляра
pub(crate) fn latest_benchmark_run(instance_name: &str) -> Option<Value> {
    let bench_dir = launcher_roots().config_home.join("nivora-benchmark");
    let mut best: Option<(u64, Value)> = None;
    if let Ok(entries) = fs::read_dir(&bench_dir) {
        for entry in entries.flatten() {
            let name = entry.file_name().to_string_lossy().to_string();
            if !name.starts_with("run-") || !name.ends_with(".json") {
                continue;
            }
            let Ok(text) = fs::read_to_string(entry.path()) else {
                continue;
            };
            let Ok(value) = serde_json::from_str::<Value>(&text) else {
                continue;
            };
            if value.get("instance").and_then(Value::as_str) != Some(instance_name) {
                continue;
            }
            let at = value.get("at").and_then(Value::as_u64).unwrap_or_default();
            if best.as_ref().map_or(true, |(top, _)| at > *top) {
                best = Some((at, value));
            }
        }
    }
    best.map(|(_, value)| value)
}

pub fn benchmark_compare(request: &Value) -> Result<Value, String> {
    let history = benchmark_history()?;
    let rows = history.as_array().cloned().unwrap_or_default();
    if rows.len() < 2 {
        return Err("Для сравнения нужно минимум два прогона".to_owned());
    }
    let pick = |key: &str, fallback: usize| -> Option<Value> {
        let id = request.get(key).and_then(Value::as_str).unwrap_or("");
        if id.is_empty() {
            return rows.get(fallback).cloned();
        }
        rows.iter()
            .find(|row| {
                row.get("at")
                    .and_then(Value::as_u64)
                    .map(|value| value.to_string())
                    == Some(id.to_owned())
            })
            .cloned()
    };
    let a = pick("a", 0).ok_or("Прогон A не найден")?;
    let b = pick("b", 1).ok_or("Прогон B не найден")?;
    let metric = |row: &Value, key: &str| row.get(key).and_then(Value::as_f64).unwrap_or(0.0);
    let delta = |key: &str| metric(&b, key) - metric(&a, key);
    Ok(json!({
        "a": a,
        "b": b,
        "delta": {
            "avg_fps": delta("avg_fps"),
            "p1_low": delta("p1_low"),
            "load_ms": delta("load_ms"),
            "cpu_avg": delta("cpu_avg"),
            "rss_mb": delta("rss_mb"),
            "gpu_avg": delta("gpu_avg"),
        },
    }))
}

/// минимальный NBT-писатель для level.dat тестового мира
struct Nbt {
    data: Vec<u8>,
}

impl Nbt {
    fn new() -> Self {
        Self { data: Vec::new() }
    }
    fn push_u8(&mut self, value: u8) {
        self.data.push(value);
    }
    fn push_i16(&mut self, value: i16) {
        self.data.extend_from_slice(&value.to_be_bytes());
    }
    fn push_i32(&mut self, value: i32) {
        self.data.extend_from_slice(&value.to_be_bytes());
    }
    fn push_i64(&mut self, value: i64) {
        self.data.extend_from_slice(&value.to_be_bytes());
    }
    fn tag_name(&mut self, tag: u8, name: &str) {
        self.push_u8(tag);
        self.push_i16(name.len() as i16);
        self.data.extend_from_slice(name.as_bytes());
    }
    fn byte(&mut self, name: &str, value: i8) {
        self.tag_name(1, name);
        self.push_u8(value as u8);
    }
    fn int(&mut self, name: &str, value: i32) {
        self.tag_name(3, name);
        self.push_i32(value);
    }
    fn long(&mut self, name: &str, value: i64) {
        self.tag_name(4, name);
        self.push_i64(value);
    }
    fn string(&mut self, name: &str, value: &str) {
        self.tag_name(8, name);
        self.push_i16(value.len() as i16);
        self.data.extend_from_slice(value.as_bytes());
    }
    fn begin_compound(&mut self, name: &str) {
        self.tag_name(10, name);
    }
    fn end_compound(&mut self) {
        self.push_u8(0);
    }
    fn begin_list(&mut self, name: &str, element_tag: u8, count: usize) {
        self.tag_name(9, name);
        self.push_u8(element_tag);
        self.push_i32(count as i32);
    }
}

fn write_benchmark_world(
    world_dir: &Path,
    version_id: &str,
    data_version: i64,
) -> Result<(), String> {
    fs::create_dir_all(world_dir)
        .map_err(|error| format!("Не удалось создать каталог мира: {error}"))?;
    let mut nbt = Nbt::new();
    nbt.begin_compound("");
    nbt.begin_compound("Data");
    nbt.int("DataVersion", data_version as i32);
    nbt.string("LevelName", WORLD_NAME);
    nbt.int("GameType", 1);
    nbt.byte("Difficulty", 0);
    nbt.byte("DifficultyLocked", 0);
    nbt.byte("hardcore", 0);
    nbt.byte("allowCommands", 1);
    nbt.byte("initialized", 1);
    nbt.long("Time", 0);
    nbt.long("DayTime", 0);
    nbt.long("LastPlayed", epoch_millis() as i64);
    nbt.long("SizeOnDisk", 0);
    nbt.int("SpawnX", 0);
    nbt.int("SpawnY", 6);
    nbt.int("SpawnZ", 0);
    if data_version >= 2578 {
        // 1.16+: генерация миров в WorldGenSettings
        nbt.begin_compound("WorldGenSettings");
        nbt.byte("bonus_chest", 0);
        nbt.byte("generate_features", 0);
        nbt.long("seed", 4242);
        nbt.begin_compound("dimensions");
        nbt.begin_compound("minecraft:overworld");
        nbt.string("type", "minecraft:overworld");
        nbt.begin_compound("generator");
        nbt.string("type", "minecraft:flat");
        nbt.begin_compound("settings");
        nbt.string("biome", "minecraft:plains");
        nbt.byte("features", 0);
        nbt.byte("lakes", 0);
        nbt.begin_list("layers", 10, 3);
        for (block, height) in [
            ("minecraft:bedrock", 1),
            ("minecraft:dirt", 2),
            ("minecraft:grass_block", 1),
        ] {
            nbt.string("block", block);
            nbt.int("height", height);
            nbt.end_compound();
        }
        nbt.end_compound();
        nbt.end_compound();
        nbt.end_compound();
        nbt.begin_compound("minecraft:the_nether");
        nbt.string("type", "minecraft:the_nether");
        nbt.begin_compound("generator");
        nbt.string("type", "minecraft:noise");
        nbt.string("settings", "minecraft:nether");
        nbt.end_compound();
        nbt.end_compound();
        nbt.begin_compound("minecraft:the_end");
        nbt.string("type", "minecraft:the_end");
        nbt.begin_compound("generator");
        nbt.string("type", "minecraft:noise");
        nbt.string("settings", "minecraft:end");
        nbt.end_compound();
        nbt.end_compound();
        nbt.end_compound();
        nbt.end_compound();
    } else {
        nbt.long("RandomSeed", 4242);
        nbt.string("generatorName", "flat");
        nbt.int("generatorVersion", 1);
        nbt.string(
            "generatorOptions",
            "minecraft:bedrock,2*minecraft:dirt,minecraft:grass_block;minecraft:plains",
        );
        nbt.byte("MapFeatures", 0);
    }
    nbt.begin_compound("Version");
    nbt.int("Id", data_version as i32);
    nbt.string("Name", version_id);
    nbt.byte("Snapshot", 0);
    nbt.end_compound();
    nbt.end_compound();
    nbt.end_compound();
    let file = File::create(world_dir.join("level.dat"))
        .map_err(|error| format!("Не удалось создать level.dat: {error}"))?;
    let mut encoder = flate2::write::GzEncoder::new(file, flate2::Compression::default());
    encoder
        .write_all(&nbt.data)
        .map_err(|error| format!("Не удалось записать level.dat: {error}"))?;
    encoder
        .finish()
        .map_err(|error| format!("Не удалось упаковать level.dat: {error}"))?;
    Ok(())
}
