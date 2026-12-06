//! изометрический превью мира: разбирает level.dat и Anvil-регионы, рисует карту
//! настоящими ванильными текстурами Minecraft (встроенный атлас world_preview_textures.rs)
use flate2::read::{GzDecoder, ZlibDecoder};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};

use super::config::ConfigStore;
use super::state::resolve_instance_path;

const SAMPLE_COLUMNS: i32 = 144;
const SAMPLE_STEP: i32 = 2;
const CONTENT_WINDOW_CAP: i32 = 400;

struct Nbt<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> Nbt<'a> {
    fn take(&mut self, n: usize) -> Result<&'a [u8], String> {
        if self.pos + n > self.data.len() {
            return Err("NBT: данные оборваны".to_owned());
        }
        let slice = &self.data[self.pos..self.pos + n];
        self.pos += n;
        Ok(slice)
    }

    fn u8v(&mut self) -> Result<u8, String> {
        Ok(self.take(1)?[0])
    }

    fn u16v(&mut self) -> Result<u16, String> {
        let s = self.take(2)?;
        Ok(u16::from_be_bytes([s[0], s[1]]))
    }

    fn i32v(&mut self) -> Result<i32, String> {
        let s = self.take(4)?;
        Ok(i32::from_be_bytes([s[0], s[1], s[2], s[3]]))
    }

    fn i64v(&mut self) -> Result<i64, String> {
        let s = self.take(8)?;
        Ok(i64::from_be_bytes([
            s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7],
        ]))
    }

    fn string(&mut self) -> Result<String, String> {
        let len = self.u16v()? as usize;
        Ok(String::from_utf8_lossy(self.take(len)?).into_owned())
    }

    fn payload(&mut self, tag: u8) -> Result<Value, String> {
        match tag {
            1 => Ok(json!(self.u8v()? as i8)),
            2 => {
                let s = self.take(2)?;
                Ok(json!(i16::from_be_bytes([s[0], s[1]])))
            }
            3 => Ok(json!(self.i32v()?)),
            4 => Ok(json!(self.i64v()?)),
            5 => {
                let s = self.take(4)?;
                Ok(json!(f32::from_be_bytes([s[0], s[1], s[2], s[3]]) as f64))
            }
            6 => {
                let s = self.take(8)?;
                Ok(json!(f64::from_be_bytes([
                    s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]
                ])))
            }
            7 => {
                let len = (self.i32v()?).max(0) as usize;
                let bytes = self.take(len)?.to_vec();
                Ok(Value::Array(
                    bytes.iter().map(|b| json!(*b as i8)).collect(),
                ))
            }
            8 => Ok(json!(self.string()?)),
            9 => {
                let item_tag = self.u8v()?;
                let len = (self.i32v()?).max(0);
                if item_tag == 0 || len == 0 {
                    return Ok(Value::Array(vec![]));
                }
                let mut items = Vec::with_capacity((len as usize).min(100_000));
                for _ in 0..len {
                    items.push(self.payload(item_tag)?);
                }
                Ok(Value::Array(items))
            }
            10 => self.compound(),
            11 => {
                let len = (self.i32v()?).max(0) as usize;
                let mut items = Vec::with_capacity(len.min(200_000));
                for _ in 0..len {
                    items.push(json!(self.i32v()?));
                }
                Ok(Value::Array(items))
            }
            12 => {
                let len = (self.i32v()?).max(0) as usize;
                let mut items = Vec::with_capacity(len.min(200_000));
                for _ in 0..len {
                    items.push(json!(self.i64v()?));
                }
                Ok(Value::Array(items))
            }
            other => Err(format!("NBT: неизвестный тег {other}")),
        }
    }

    fn compound(&mut self) -> Result<Value, String> {
        let mut map = serde_json::Map::new();
        loop {
            let tag = self.u8v()?;
            if tag == 0 {
                return Ok(Value::Object(map));
            }
            let name = self.string()?;
            let value = self.payload(tag)?;
            map.insert(name, value);
        }
    }

    fn root(&mut self) -> Result<Value, String> {
        let tag = self.u8v()?;
        if tag != 10 {
            return Err("NBT: корень не compound".to_owned());
        }
        let _name = self.string()?;
        self.compound()
    }
}

pub(crate) fn decode_nbt_bytes(raw: &[u8]) -> Result<Value, String> {
    if raw.len() >= 2 && raw[0] == 0x1f && raw[1] == 0x8b {
        let mut out = Vec::new();
        GzDecoder::new(raw)
            .read_to_end(&mut out)
            .map_err(|error| format!("NBT: gzip не читается: {error}"))?;
        return Nbt { data: &out, pos: 0 }.root();
    }
    if raw.len() >= 2 && raw[0] == 0x78 {
        let mut out = Vec::new();
        ZlibDecoder::new(raw)
            .read_to_end(&mut out)
            .map_err(|error| format!("NBT: zlib не читается: {error}"))?;
        return Nbt { data: &out, pos: 0 }.root();
    }
    Nbt { data: raw, pos: 0 }.root()
}

fn ceil_log2(value: usize) -> u32 {
    let mut bits = 4u32;
    while (1usize << bits) < value {
        bits += 1;
    }
    bits
}

#[derive(Clone)]
struct SectionBlocks {
    palette: Vec<String>,
    props: Vec<String>,
    bits: u32,
    per_long: u32,
    mask: u64,
    data: Vec<i64>,
    air_only: bool,
}

impl SectionBlocks {
    fn parse(section: &Value) -> Option<SectionBlocks> {
        let states = section.get("block_states").unwrap_or(section);
        let palette_value = states.get("palette")?;
        let palette_value = match palette_value {
            Value::Array(items) => items,
            _ => return None,
        };
        let mut palette: Vec<String> = Vec::new();
        let mut props: Vec<String> = Vec::new();
        for entry in palette_value {
            let Some(name) = entry.get("Name").and_then(Value::as_str) else {
                continue;
            };
            palette.push(name.to_owned());
            props.push(properties_code(entry.get("Properties")));
        }
        if palette.is_empty() {
            return None;
        }
        let air_only = palette.iter().all(|name| {
            let base = name.trim_start_matches("minecraft:");
            base == "air" || base == "cave_air" || base == "void_air"
        });
        let data = states
            .get("data")
            .and_then(Value::as_array)
            .map(|items| items.iter().filter_map(Value::as_i64).collect::<Vec<i64>>())
            .unwrap_or_default();
        let bits = if palette.len() <= 1 {
            4
        } else {
            ceil_log2(palette.len())
        };
        Some(SectionBlocks {
            per_long: 64 / bits,
            mask: (1u64 << bits) - 1,
            bits,
            palette,
            props,
            data,
            air_only,
        })
    }

    fn block_full(&self, x: usize, y: usize, z: usize) -> Option<(&str, &str)> {
        if self.data.is_empty() {
            let index = self.palette.first()?;
            return Some((
                index.as_str(),
                self.props.first().map(String::as_str).unwrap_or(""),
            ));
        }
        let index = y * 256 + z * 16 + x;
        let per = self.per_long.max(1) as usize;
        let long = self.data.get(index / per)?;
        let shift = ((index % per) as u32) * self.bits;
        let palette_index = (((*long as u64) >> shift) & self.mask) as usize;
        let name = self.palette.get(palette_index)?;
        Some((
            name.as_str(),
            self.props
                .get(palette_index)
                .map(String::as_str)
                .unwrap_or(""),
        ))
    }
}

fn properties_code(value: Option<&Value>) -> String {
    let Some(Value::Object(map)) = value else {
        return String::new();
    };
    let mut parts: Vec<String> = map
        .iter()
        .filter_map(|(key, value)| value.as_str().map(|item| format!("{key}={item}")))
        .collect();
    parts.sort();
    parts.join(";")
}

const MAP_PIXEL: i32 = 16;

pub(crate) struct Rendered {
    pub(crate) buf: Vec<u8>,
    pub(crate) width: i32,
    pub(crate) height: i32,
    pub(crate) focus: Option<(i32, i32, i32, i32)>,
    pub(crate) spawn_px: Option<(i32, i32)>,
    pub(crate) top_faces: usize,
    pub(crate) side_faces: usize,
}

/// максимальное mtime среди region-файлов мира: ключ кэша превью. Мир
/// меняется — штамп растёт, кэш честно перестраивается
fn region_stamp(world: &Path) -> u64 {
    let Ok(entries) = fs::read_dir(world.join("region")) else {
        return 0;
    };
    let mut stamp = 0u64;
    for entry in entries.flatten() {
        if entry.path().extension().and_then(|item| item.to_str()) != Some("mca") {
            continue;
        }
        if let Ok(meta) = entry.metadata() {
            if let Ok(modified) = meta.modified() {
                if let Ok(secs) = modified.duration_since(std::time::UNIX_EPOCH) {
                    stamp = stamp.max(secs.as_secs());
                }
            }
        }
    }
    stamp
}

fn fnv1a(bytes: &[u8]) -> u32 {
    let mut hash: u32 = 0x811c_9dc5;
    for &byte in bytes {
        hash ^= byte as u32;
        hash = hash.wrapping_mul(0x0100_0193);
    }
    hash
}

/// вес региона = размер файла .mca (в квадрате, чтобы окно прилипало к
/// доминирующему скоплению): у постройки он на порядки больше, чем у
/// сгенерированного океана, поэтому взвешенный центр регионов держит окно
/// выборки на постройке, даже когда сгенерированный мир растянул bbox
fn content_center(world: &Path) -> Option<(i32, i32)> {
    let Ok(entries) = fs::read_dir(world.join("region")) else {
        return None;
    };
    let mut total = 0f64;
    let mut weight_x = 0f64;
    let mut weight_z = 0f64;
    for entry in entries.flatten() {
        let path = entry.path();
        if path.extension().and_then(|item| item.to_str()) != Some("mca") {
            continue;
        }
        let size = match entry.metadata() {
            Ok(meta) => meta.len(),
            Err(_) => continue,
        };
        if size < 8192 {
            continue;
        }
        let stem = path
            .file_stem()
            .and_then(|item| item.to_str())
            .unwrap_or("");
        let parts: Vec<&str> = stem.split('.').collect();
        if parts.len() != 3 || parts[0] != "r" {
            continue;
        }
        let (Ok(rx), Ok(rz)) = (parts[1].parse::<i32>(), parts[2].parse::<i32>()) else {
            continue;
        };
        let weight = size as f64 * size as f64;
        total += weight;
        weight_x += (rx * 512 + 256) as f64 * weight;
        weight_z += (rz * 512 + 256) as f64 * weight;
    }
    if total == 0.0 {
        return None;
    }
    Some(((weight_x / total) as i32, (weight_z / total) as i32))
}

/// заголовки регионов вокруг спавна дают bbox реального контента мира:
/// раскрываем кольца регионов, пока встречаются непустые чанки
fn content_bounds(world: &Path, spawn_x: i32, spawn_z: i32) -> Option<(i32, i32, i32, i32)> {
    let spawn_region = (spawn_x >> 9, spawn_z >> 9);
    let mut min_cx = i32::MAX;
    let mut min_cz = i32::MAX;
    let mut max_cx = i32::MIN;
    let mut max_cz = i32::MIN;
    let mut found = 0usize;
    for ring in 0..=4i32 {
        let mut ring_found = 0usize;
        for dx in -ring..=ring {
            for dz in -ring..=ring {
                if dx.abs() != ring && dz.abs() != ring {
                    continue;
                }
                let (rx, rz) = (spawn_region.0 + dx, spawn_region.1 + dz);
                // для bbox достаточно таблицы оффсетов чанков (первые 8 КиБ .mca):
                // целый файл в плотных мирах — десятки МБ на регион
                let mut header = vec![0u8; 8192];
                let Ok(mut file) =
                    fs::File::open(world.join("region").join(format!("r.{rx}.{rz}.mca")))
                else {
                    continue;
                };
                let header_len = file.read(&mut header).unwrap_or(0);
                if header_len < 8192 {
                    continue;
                }
                let bytes = &header[..8192];
                for index in 0..1024usize {
                    let head = &bytes[index * 4..index * 4 + 4];
                    let offset =
                        ((head[0] as usize) << 16) | ((head[1] as usize) << 8) | head[2] as usize;
                    if offset == 0 {
                        continue;
                    }
                    let cx = rx * 32 + (index % 32) as i32;
                    let cz = rz * 32 + (index / 32) as i32;
                    min_cx = min_cx.min(cx);
                    min_cz = min_cz.min(cz);
                    max_cx = max_cx.max(cx);
                    max_cz = max_cz.max(cz);
                    ring_found += 1;
                }
            }
        }
        found += ring_found;
        if ring >= 1 && ring_found == 0 {
            break;
        }
    }
    if found == 0 {
        return None;
    }
    Some((min_cx * 16, min_cz * 16, max_cx * 16 + 15, max_cz * 16 + 15))
}

fn resolve_world_dir(saves: &Path, requested: &str) -> Result<(PathBuf, String), String> {
    let world: PathBuf = if requested.trim().is_empty() {
        let mut worlds: Vec<PathBuf> = saves
            .read_dir()
            .map(|entries| {
                entries
                    .flatten()
                    .map(|entry| entry.path())
                    .filter(|path| path.join("level.dat").is_file())
                    .collect()
            })
            .unwrap_or_default();
        worlds.sort();
        worlds.pop().ok_or("В экземпляре нет миров для превью")?
    } else {
        let path = saves.join(requested);
        if !path.join("level.dat").is_file() {
            return Err("Мир не найден".to_owned());
        }
        path
    };
    let world_folder = world
        .file_name()
        .map(|value| value.to_string_lossy().into_owned())
        .unwrap_or_default();
    Ok((world, world_folder))
}

fn request_world(request: &Value) -> Result<(PathBuf, PathBuf, String), String> {
    let config = ConfigStore::load()?;
    let game_dir = config.game_dir()?;
    let name = request
        .get("instance")
        .and_then(Value::as_str)
        .ok_or("Не указан экземпляр")?;
    let instance_path = resolve_instance_path(&game_dir, name).ok_or("Экземпляр не найден")?;
    let requested = request.get("world").and_then(Value::as_str).unwrap_or("");
    let (world, world_folder) = resolve_world_dir(&instance_path.join("saves"), requested)?;
    Ok((instance_path, world, world_folder))
}

/// точки смерти из логов: строки со смертью игрока. Ванильный клиент пишет
/// смерть как [CHAT]-строку без координат, серверные и модовые логи обычно
/// содержат «(x, y, z)» в самой строке или соседней — берём оттуда. Смерти без
/// координат на карту не попадают.
fn collect_deaths(instance: &Path) -> Vec<Value> {
    const DEATH_WORDS: [&str; 30] = [
        "fell from a high place",
        "fell out of the world",
        "fell off",
        "hit the ground too hard",
        "was slain by",
        "was shot by",
        "was pummeled by",
        "blown up by",
        "was killed by",
        "was impaled by",
        "was skewered",
        "was squashed",
        "went up in flames",
        "burned to death",
        "drowned",
        "starved to death",
        "suffocated in a wall",
        "was struck by lightning",
        "withered away",
        "tried to swim in lava",
        "was frozen",
        "умер",
        "умерла",
        "погиб",
        "был убит",
        "упал с высоты",
        "выпал из мира",
        "сгорел",
        "утонул",
        "испустил дух",
    ];
    const MAX_DEATHS: usize = 200;
    const MAX_LOOKAHEAD: usize = 2;
    let logs_dir = instance.join("logs");
    let mut files: Vec<std::path::PathBuf> = match fs::read_dir(&logs_dir) {
        Ok(entries) => entries
            .filter_map(|entry| entry.ok())
            .map(|entry| entry.path())
            .filter(|path| {
                path.file_name()
                    .and_then(|name| name.to_str())
                    .map(|name| name == "latest.log" || name.ends_with(".log.gz"))
                    .unwrap_or(false)
            })
            .collect(),
        Err(_) => Vec::new(),
    };
    files.sort();
    let mut deaths: Vec<Value> = Vec::new();
    let mut seen: std::collections::HashSet<(i64, i64, i64, String)> =
        std::collections::HashSet::new();
    for path in files {
        let lines = read_log_lines(&path);
        let mut index = 0usize;
        while index < lines.len() {
            let lower = lines[index].to_lowercase();
            if !DEATH_WORDS.iter().any(|word| lower.contains(word)) {
                index += 1;
                continue;
            }
            let cause = death_cause(&lines[index]);
            let mut coords = find_coords(&lines[index]);
            if coords.is_none() {
                for offset in 1..=MAX_LOOKAHEAD {
                    let next = lines.get(index + offset).map(String::as_str).unwrap_or("");
                    if next.is_empty() {
                        break;
                    }
                    // соседняя строка относится к этой смерти, только если сама
                    // не описывает другую смерть
                    let next_lower = next.to_lowercase();
                    if DEATH_WORDS.iter().any(|word| next_lower.contains(word)) {
                        break;
                    }
                    if let Some(found) = find_coords(next) {
                        coords = Some(found);
                        index += offset;
                        break;
                    }
                }
            }
            if let Some((x, y, z)) = coords {
                let key = (
                    x.round() as i64,
                    y.round() as i64,
                    z.round() as i64,
                    cause.chars().take(48).collect::<String>(),
                );
                if seen.insert(key) {
                    deaths.push(json!({
                        "x": x,
                        "y": y,
                        "z": z,
                        "ts": log_timestamp(&lines[index]),
                        "cause": cause,
                    }));
                }
            }
            index += 1;
        }
    }
    if deaths.len() > MAX_DEATHS {
        deaths.split_off(deaths.len() - MAX_DEATHS)
    } else {
        deaths
    }
}

fn read_log_lines(path: &Path) -> Vec<String> {
    use std::io::Read as _;
    const MAX_LOG_BYTES: usize = 32 * 1024 * 1024;
    let raw = match fs::read(path) {
        Ok(bytes) if bytes.len() <= MAX_LOG_BYTES => bytes,
        Ok(bytes) => {
            let start = bytes.len() - MAX_LOG_BYTES;
            let offset = bytes[start..]
                .iter()
                .position(|byte| *byte == b'\n')
                .map(|found| start + found + 1)
                .unwrap_or(start);
            bytes[offset..].to_vec()
        }
        Err(_) => return Vec::new(),
    };
    let text = if path.extension().and_then(|ext| ext.to_str()) == Some("gz") {
        let mut decoder = flate2::read::GzDecoder::new(raw.as_slice());
        let mut out = Vec::new();
        match decoder.read_to_end(&mut out) {
            Ok(_) => String::from_utf8_lossy(&out).into_owned(),
            Err(_) => return Vec::new(),
        }
    } else {
        String::from_utf8_lossy(&raw).into_owned()
    };
    text.lines().map(|line| line.to_owned()).collect()
}

fn death_cause(line: &str) -> String {
    let mut text = line.trim();
    // срезаем «[10:15:01] [Render thread/INFO]:» и «[CHAT]»
    if let Some(end) = text.find("]: ") {
        let head = &text[..end];
        if head.starts_with('[') {
            text = &text[end + 3..];
        }
    }
    let text = text.strip_prefix("[CHAT] ").unwrap_or(text).trim();
    let mut cause = String::new();
    for (count, char) in text.chars().enumerate() {
        if count >= 100 {
            cause.push('…');
            break;
        }
        cause.push(char);
    }
    cause
}

fn log_timestamp(line: &str) -> String {
    let mut token = String::new();
    for char in line.chars() {
        if char.is_ascii_digit() || char == ':' {
            token.push(char);
        } else {
            if token.matches(':').count() == 2
                && token.chars().filter(|item| item.is_ascii_digit()).count() >= 4
            {
                return token;
            }
            token.clear();
        }
    }
    if token.matches(':').count() == 2
        && token.chars().filter(|item| item.is_ascii_digit()).count() >= 4
    {
        token
    } else {
        String::new()
    }
}

/// «(x, y, z)» или «x, y, z» в произвольном месте строки
fn find_coords(line: &str) -> Option<(f64, f64, f64)> {
    let bytes = line.as_bytes();
    let mut index = 0usize;
    while index < bytes.len() {
        if bytes[index] == b'-' || bytes[index].is_ascii_digit() {
            let mut starts = [0usize; 3];
            let mut ends = [0usize; 3];
            let mut ok = true;
            for part in 0..3 {
                let begin = index;
                if bytes.get(begin) == Some(&b'-') {
                    index += 1;
                }
                let digits_start = index;
                while index < bytes.len() && (bytes[index].is_ascii_digit() || bytes[index] == b'.')
                {
                    index += 1;
                }
                if index == digits_start {
                    ok = false;
                    break;
                }
                starts[part] = begin;
                ends[part] = index;
                if part < 2 {
                    if bytes.get(index) == Some(&b',') {
                        index += 1;
                    }
                    if bytes.get(index) == Some(&b' ') {
                        index += 1;
                    }
                    match bytes.get(index) {
                        Some(&byte) if byte == b'-' || byte.is_ascii_digit() => {}
                        _ => {
                            ok = false;
                            break;
                        }
                    }
                }
            }
            if ok {
                let x: f64 = line
                    .get(starts[0]..ends[0])
                    .and_then(|part| part.parse().ok())?;
                let y: f64 = line
                    .get(starts[1]..ends[1])
                    .and_then(|part| part.parse().ok())?;
                let z: f64 = line
                    .get(starts[2]..ends[2])
                    .and_then(|part| part.parse().ok())?;
                if x.abs() < 30_000_000.0 && y.abs() < 4000.0 && z.abs() < 30_000_000.0 {
                    return Some((x, y, z));
                }
            }
        } else {
            index += 1;
        }
    }
    None
}

pub fn instance_world_preview(request: &Value) -> Result<Value, String> {
    let (instance_path, world, world_folder) = request_world(request)?;
    let deaths = collect_deaths(&instance_path);
    let mode = if request.get("mode").and_then(Value::as_str) == Some("iso") {
        "iso"
    } else {
        "map"
    };
    let level = decode_nbt_bytes(
        &fs::read(world.join("level.dat"))
            .map_err(|error| format!("level.dat не читается: {error}"))?,
    )?;
    let data = level.get("Data").cloned().unwrap_or(json!({}));
    let raw_name = data
        .get("LevelName")
        .and_then(Value::as_str)
        .unwrap_or("мир");
    let mut cleaned = String::with_capacity(raw_name.len());
    let mut chars = raw_name.chars();
    while let Some(char) = chars.next() {
        if char == '\u{a7}' {
            chars.next();
            continue;
        }
        cleaned.push(char);
    }
    let world_name = cleaned.trim().to_owned();
    let spawn_x = data.get("SpawnX").and_then(Value::as_i64).unwrap_or(0) as i32;
    let spawn_z = data.get("SpawnZ").and_then(Value::as_i64).unwrap_or(0) as i32;
    // кэш превью: пока region-файлы мира не менялись, повторное открытие
    // отдаёт готовый PNG без разбора мира и рендера. Смерти, имя и путь
    // мира всегда свежие — они не зависят от рендера
    let cache_stamp = region_stamp(&world);
    let cache_dir = super::state::launcher_roots()
        .cache_home
        .join("world_previews");
    let cache_base = format!(
        "preview-{}-{}-v{}-{:08x}",
        world_folder.replace(['/', '\\', ':', ' '], "_"),
        mode,
        cache_stamp,
        fnv1a(world.to_string_lossy().as_bytes())
    );
    if cache_stamp > 0 {
        let cache_png = cache_dir.join(format!("{}.png", cache_base));
        let cache_meta = cache_dir.join(format!("{}.json", cache_base));
        if let (Ok(bytes), Ok(meta_text)) = (fs::read(&cache_png), fs::read_to_string(&cache_meta))
        {
            if let Ok(mut cached) = serde_json::from_str::<serde_json::Value>(&meta_text) {
                cached["png_path"] = json!(cache_png.display().to_string());
                cached["png_base64"] = if bytes.len() <= 1_500_000 {
                    use base64::Engine as _;
                    json!(base64::engine::general_purpose::STANDARD.encode(&bytes))
                } else {
                    serde_json::Value::Null
                };
                cached["world"] = json!(world_name);
                cached["world_folder"] = json!(world_folder);
                cached["deaths"] = json!(deaths);
                return Ok(cached);
            }
        }
    }
    // Окно выборки по реальному контенту: заголовки регионов вокруг спавна
    // дают bbox непустых чанков. Компактные миры (паркур, спираль, острова)
    // рендерятся целиком, плотные падают на окно спавна.
    let content = content_bounds(&world, spawn_x, spawn_z);
    // Контент шире окна: центрируем окно на содержимом, а не на спавне —
    // длинные спирали и паркур иначе обрезаются до точки входа
    let mut window = match content {
        Some((x0, z0, x1, z1)) => {
            let span = (x1 - x0).max(z1 - z0);
            if span <= CONTENT_WINDOW_CAP {
                (x0 - 8, z0 - 8, x1 + 8, z1 + 8)
            } else {
                let half = CONTENT_WINDOW_CAP / 2 + 8;
                // сгенерированный океан растягивает bbox, и окно по его центру
                // уходит с постройки: карта показывает только воду. Центр окна
                // держим на самом плотном контенте мира
                let (cx, cz) = content_center(&world).unwrap_or(((x0 + x1) / 2, (z0 + z1) / 2));
                (cx - half, cz - half, cx + half, cz + half)
            }
        }
        None => {
            let half = SAMPLE_COLUMNS / 2;
            (
                spawn_x - (half - 1) * SAMPLE_STEP,
                spawn_z - (half - 1) * SAMPLE_STEP,
                spawn_x + (half - 1) * SAMPLE_STEP,
                spawn_z + (half - 1) * SAMPLE_STEP,
            )
        }
    };
    // выборка всегда шагом 1: тонкие структуры шириной в блок перестают
    // «шахматить», плотные миры рисуются настоящими блоками, а не тайлами
    // 2×2 (диалог зумит, и укрупнённые клетки выглядят размытыми пятнами).
    // Шаг 2 остаётся только запасным сценарием для патологически широких
    // окон, чтобы не съесть память
    let window_area = (window.2 - window.0 + 1).max(1) * (window.3 - window.1 + 1).max(1);
    let step = if window_area <= 250_000 {
        1
    } else {
        SAMPLE_STEP
    };
    let top_only = mode != "iso";
    let mut collected = super::world_preview_ffi::collect(
        &world, window.0, window.1, window.2, window.3, step, top_only,
    )?;
    if collected.columns == 0 {
        // content_bounds может натянуться на два далёких скопления с пустой
        // серединой: окно по центру bbox тогда берёт пустоту и мир «не
        // найден». Пробуем точку контента, ближайшую к спавну, затем углы
        // bbox — что-нибудь из этого лежит на постройке
        if let Some((x0, z0, x1, z1)) = content {
            let half = ((window.2 - window.0) / 2).max(8);
            let mut centers = vec![(spawn_x.clamp(x0, x1), spawn_z.clamp(z0, z1))];
            for (cx, cz) in [(x0, z0), (x1, z0), (x0, z1), (x1, z1)] {
                centers.push((cx, cz));
            }
            for (cx, cz) in centers {
                let alt = (cx - half, cz - half, cx + half, cz + half);
                let found = super::world_preview_ffi::collect(
                    &world, alt.0, alt.1, alt.2, alt.3, step, top_only,
                )?;
                if found.columns > 0 {
                    collected = found;
                    window = alt;
                    break;
                }
            }
        }
    }
    if collected.columns == 0 {
        return Err("В области спавна нет разобранных чанков".to_owned());
    }
    let win_w = (window.2 - window.0 + 1).max(1);
    let map_px = (4864 / (win_w + 1)).clamp(4, MAP_PIXEL);
    let rendered = super::world_preview_ffi::render(
        mode == "iso",
        &collected.packed,
        step,
        spawn_x,
        spawn_z,
        window.0,
        window.1,
        win_w,
        map_px,
    )?;

    let (top_faces, side_faces) = (rendered.top_faces, rendered.side_faces);
    // карта рендерится квадратом на всю область выборки; обрезаем до контента
    let mut spawn_px = rendered.spawn_px;
    // мировые координаты левого верхнего пикселя карты: после обрезки до
    // контента спавн может остаться за кадром, а маркерам (смерти, метки,
    // поиск) всё равно нужна привязка картинки к миру
    let mut map_origin: Option<(f64, f64)> = if mode == "map" {
        Some((window.0 as f64, window.1 as f64))
    } else {
        None
    };
    let (buf, width, height, focus) = if mode == "iso" {
        (
            rendered.buf,
            rendered.width,
            rendered.height,
            rendered.focus,
        )
    } else {
        match rendered.focus {
            Some((fx, fy, fx1, fy1)) => {
                const CROP_MARGIN: i32 = 24;
                let mut x0 = (fx - CROP_MARGIN).max(0);
                let mut y0 = (fy - CROP_MARGIN).max(0);
                let mut x1 = (fx1 + CROP_MARGIN).min(rendered.width);
                let mut y1 = (fy1 + CROP_MARGIN).min(rendered.height);
                // пол кропа: узкий остаток контента (тонкая спираль среди
                // сгенерированного океана) не должен превращать карту в
                // нечитаемый зум-фрагмент — расширяем прямоугольник до минимума
                const CROP_FLOOR_BLOCKS: i32 = 128;
                let crop_floor = CROP_FLOOR_BLOCKS * map_px;
                if crop_floor > 0 {
                    if x1 - x0 < crop_floor {
                        let mid = (x0 + x1) / 2;
                        x0 = (mid - crop_floor / 2).max(0);
                        x1 = (x0 + crop_floor).min(rendered.width);
                        if x1 - x0 < crop_floor {
                            x0 = (x1 - crop_floor).max(0);
                        }
                    }
                    if y1 - y0 < crop_floor {
                        let mid = (y0 + y1) / 2;
                        y0 = (mid - crop_floor / 2).max(0);
                        y1 = (y0 + crop_floor).min(rendered.height);
                        if y1 - y0 < crop_floor {
                            y0 = (y1 - crop_floor).max(0);
                        }
                    }
                }
                if x1 > x0 && y1 > y0 {
                    let new_width = x1 - x0;
                    let new_height = y1 - y0;
                    let mut cropped = vec![0u8; (new_width * new_height * 4) as usize];
                    for row in 0..new_height {
                        let src_index = ((y0 + row) * rendered.width + x0) as usize * 4;
                        let dst_index = (row * new_width) as usize * 4;
                        let len = new_width as usize * 4;
                        cropped[dst_index..dst_index + len]
                            .copy_from_slice(&rendered.buf[src_index..src_index + len]);
                    }
                    spawn_px = spawn_px
                        .map(|(sx, sy)| (sx - x0, sy - y0))
                        .filter(|&(sx, sy)| {
                            sx >= 0 && sy >= 0 && sx < new_width && sy < new_height
                        });
                    map_origin = map_origin.map(|(origin_x, origin_z)| {
                        (
                            origin_x + x0 as f64 / map_px as f64,
                            origin_z + y0 as f64 / map_px as f64,
                        )
                    });
                    (cropped, new_width, new_height, None)
                } else {
                    (
                        rendered.buf,
                        rendered.width,
                        rendered.height,
                        rendered.focus,
                    )
                }
            }
            None => (
                rendered.buf,
                rendered.width,
                rendered.height,
                rendered.focus,
            ),
        }
    };
    // файл превью = сам кэш-файл: следующий запуск с тем же штампом мира
    // переиспользует его без рендера
    let out_path = cache_dir.join(format!("{}.png", cache_base));
    // кодируем один раз: раньше PNG кодировался дважды (в base64 и в файл)
    let png_bytes = super::world_preview_ffi::encode_png(width as u32, height as u32, &buf)?;
    if let Some(parent) = out_path.parent() {
        fs::create_dir_all(parent)
            .map_err(|error| format!("Не удалось создать каталог превью: {error}"))?;
    }
    fs::write(&out_path, &png_bytes)
        .map_err(|error| format!("Не удалось создать превью: {error}"))?;
    let png_base64 = if png_bytes.len() <= 1_500_000 {
        use base64::Engine as _;
        json!(base64::engine::general_purpose::STANDARD.encode(&png_bytes))
    } else {
        // большие превью грузятся по png_path (asset-протокол): мегабайты
        // base64 через IPC тормозят открытие карты на плотных мирах
        serde_json::Value::Null
    };
    let result = json!({
        "png_path": out_path.to_string_lossy(),
        "png_base64": png_base64,
        "width": width,
        "height": height,
        "mode": mode,
        "world": world_name,
        "world_folder": world_folder,
        "columns": collected.columns,
        "blocks": collected.blocks,
        "top_faces": top_faces,
        "side_faces": side_faces,
        "spawn": { "x": spawn_x, "z": spawn_z },
        "deaths": deaths,
        "block_px": if mode == "map" {
            map_px
        } else {
            MAP_PIXEL
        },
        "map_origin": match map_origin {
            Some((origin_x, origin_z)) => json!({ "x": origin_x, "z": origin_z }),
            None => serde_json::Value::Null,
        },
        "spawn_px": match spawn_px {
            Some((sx, sy)) => json!({ "x": sx, "y": sy }),
            None => serde_json::Value::Null,
        },
        "focus": match focus {
            Some((fx, fy, fx1, fy1)) => {
                json!({ "x": fx, "y": fy, "w": fx1 - fx, "h": fy1 - fy })
            }
            None => serde_json::Value::Null,
        },
    });
    let _ = fs::write(
        cache_dir.join(format!("{}.json", cache_base)),
        serde_json::to_string(&result).unwrap_or_default(),
    );
    Ok(result)
}

// ---------------------------------------------------------------------------
// Карта мира 2.0: поиск по чанкам (структуры, биомы, руды) и метки игрока
// ---------------------------------------------------------------------------

const SEARCH_REGION_RINGS: i32 = 4;
const SEARCH_CHUNK_CAP: usize = 2400;
const SEARCH_STRUCTURE_CAP: usize = 240;
const SEARCH_BIOME_CAP: usize = 320;
const SEARCH_ORE_CAP: usize = 1200;
const ORE_SECTION_HITS: usize = 6;

fn is_ore_name(base: &str) -> bool {
    base.ends_with("_ore") || base == "ancient_debris"
}

fn load_chunk_root(file: &[u8], lcx: usize, lcz: usize) -> Option<Value> {
    if file.len() < 8192 {
        return None;
    }
    let index = lcz * 32 + lcx;
    let head = &file[index * 4..index * 4 + 4];
    let offset = ((head[0] as usize) << 16) | ((head[1] as usize) << 8) | head[2] as usize;
    if offset == 0 {
        return None;
    }
    let start = offset * 4096;
    if start + 5 > file.len() {
        return None;
    }
    let length = u32::from_be_bytes([
        file[start],
        file[start + 1],
        file[start + 2],
        file[start + 3],
    ]) as usize;
    let compression = file[start + 4];
    if length == 0 || start + 4 + length > file.len() {
        return None;
    }
    let body = &file[start + 5..start + 4 + length];
    match compression {
        1 => {
            let mut out = Vec::new();
            GzDecoder::new(body).read_to_end(&mut out).ok()?;
            Nbt { data: &out, pos: 0 }.root().ok()
        }
        2 => {
            let mut out = Vec::new();
            ZlibDecoder::new(body).read_to_end(&mut out).ok()?;
            Nbt { data: &out, pos: 0 }.root().ok()
        }
        3 => Nbt { data: body, pos: 0 }.root().ok(),
        _ => None,
    }
}

/// поиск по миру: структуры (starts в чанках), биомы (палитры секций) и руды
/// (полный разбор секций с рудами в палитре). Регионы раскрываются кольцами
/// вокруг спавна, ограничение по чанкам и по числу попаданий на каждый вид.
pub fn world_search(request: &Value) -> Result<Value, String> {
    let (_instance_path, world, _world_folder) = request_world(request)?;
    let kinds: std::collections::HashSet<String> = request
        .get("kinds")
        .and_then(Value::as_array)
        .map(|items| {
            items
                .iter()
                .filter_map(Value::as_str)
                .map(str::to_owned)
                .collect()
        })
        .unwrap_or_else(|| {
            ["structures", "biomes", "ores"]
                .iter()
                .map(|kind| (*kind).to_owned())
                .collect()
        });
    let want = |kind: &str| kinds.contains(kind);
    let level = decode_nbt_bytes(
        &fs::read(world.join("level.dat"))
            .map_err(|error| format!("level.dat не читается: {error}"))?,
    )?;
    let data = level.get("Data").cloned().unwrap_or(json!({}));
    let spawn_x = data.get("SpawnX").and_then(Value::as_i64).unwrap_or(0) as i32;
    let spawn_z = data.get("SpawnZ").and_then(Value::as_i64).unwrap_or(0) as i32;
    let spawn_region = (spawn_x >> 9, spawn_z >> 9);
    let mut structures: Vec<Value> = Vec::new();
    let mut biomes: Vec<Value> = Vec::new();
    let mut ores: Vec<Value> = Vec::new();
    let mut structure_seen: std::collections::HashSet<(String, i64, i64)> = Default::default();
    let mut biome_seen: std::collections::HashSet<String> = Default::default();
    let mut chunk_count = 0usize;
    'rings: for ring in 0..=SEARCH_REGION_RINGS {
        for dx in -ring..=ring {
            for dz in -ring..=ring {
                if dx.abs() != ring && dz.abs() != ring {
                    continue;
                }
                let (rx, rz) = (spawn_region.0 + dx, spawn_region.1 + dz);
                let Ok(bytes) = fs::read(world.join("region").join(format!("r.{rx}.{rz}.mca")))
                else {
                    continue;
                };
                for lcx in 0..32usize {
                    for lcz in 0..32usize {
                        if chunk_count >= SEARCH_CHUNK_CAP {
                            break 'rings;
                        }
                        let Some(root) = load_chunk_root(&bytes, lcx, lcz) else {
                            continue;
                        };
                        chunk_count += 1;
                        let cx = rx * 32 + lcx as i32;
                        let cz = rz * 32 + lcz as i32;
                        let base_x = cx * 16 + 8;
                        let base_z = cz * 16 + 8;
                        if want("structures") {
                            if let Some(starts) = root
                                .get("structures")
                                .and_then(|item| item.get("starts"))
                                .and_then(Value::as_object)
                            {
                                for (id, start) in starts {
                                    let Some(bb) = start.get("bb").and_then(Value::as_array) else {
                                        continue;
                                    };
                                    let coords: Vec<i64> =
                                        bb.iter().filter_map(Value::as_i64).collect();
                                    if coords.len() != 6
                                        || coords[0] > coords[3]
                                        || coords[2] > coords[5]
                                    {
                                        continue;
                                    }
                                    let clean = id.trim_start_matches("minecraft:").to_owned();
                                    let x = (coords[0] + coords[3]) / 2;
                                    let z = (coords[2] + coords[5]) / 2;
                                    if !structure_seen.insert((clean.clone(), x, z)) {
                                        continue;
                                    }
                                    if structures.len() < SEARCH_STRUCTURE_CAP {
                                        structures.push(json!({
                                            "name": clean,
                                            "x": x,
                                            "y": (coords[1] + coords[4]) / 2,
                                            "z": z,
                                        }));
                                    }
                                }
                            }
                        }
                        if !want("biomes") && !want("ores") {
                            continue;
                        }
                        let Some(sections) = root.get("sections").and_then(Value::as_array) else {
                            continue;
                        };
                        let mut chunk_biomes: std::collections::HashSet<String> =
                            Default::default();
                        for section in sections {
                            let sy = section.get("Y").and_then(Value::as_i64).unwrap_or(0);
                            if want("biomes") && biomes.len() < SEARCH_BIOME_CAP {
                                if let Some(palette) = section
                                    .get("biomes")
                                    .and_then(|item| item.get("palette"))
                                    .and_then(Value::as_array)
                                {
                                    for entry in palette {
                                        let Some(raw) = entry.as_str() else {
                                            continue;
                                        };
                                        if !chunk_biomes.insert(raw.to_owned()) {
                                            continue;
                                        }
                                        let clean = raw.trim_start_matches("minecraft:").to_owned();
                                        if biome_seen.insert(clean.clone())
                                            && !biomes.iter().any(|item| {
                                                item.get("name").and_then(Value::as_str)
                                                    == Some(clean.as_str())
                                            })
                                        {
                                            biomes.push(json!({
                                                "name": clean,
                                                "x": base_x,
                                                "y": sy * 16 + 8,
                                                "z": base_z,
                                            }));
                                        }
                                    }
                                }
                            }
                            if want("ores") && ores.len() < SEARCH_ORE_CAP {
                                let Some(blocks) = SectionBlocks::parse(section) else {
                                    continue;
                                };
                                if blocks.air_only {
                                    continue;
                                }
                                let has_ore = blocks
                                    .palette
                                    .iter()
                                    .any(|raw| is_ore_name(raw.trim_start_matches("minecraft:")));
                                if !has_ore {
                                    continue;
                                }
                                let mut section_counts: HashMap<String, usize> = HashMap::new();
                                for y in 0..16usize {
                                    for z in 0..16usize {
                                        for x in 0..16usize {
                                            let Some((raw, _)) = blocks.block_full(x, y, z) else {
                                                continue;
                                            };
                                            let base = raw.trim_start_matches("minecraft:");
                                            if !is_ore_name(base) {
                                                continue;
                                            }
                                            let count =
                                                section_counts.entry(base.to_owned()).or_insert(0);
                                            if *count >= ORE_SECTION_HITS {
                                                continue;
                                            }
                                            *count += 1;
                                            if ores.len() >= SEARCH_ORE_CAP {
                                                break 'rings;
                                            }
                                            ores.push(json!({
                                                "name": base,
                                                "x": i64::from(cx) * 16 + x as i64,
                                                "y": sy * 16 + y as i64,
                                                "z": i64::from(cz) * 16 + z as i64,
                                            }));
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Ok(json!({
        "structures": structures,
        "biomes": biomes,
        "ores": ores,
        "scanned": chunk_count,
        "spawn": { "x": spawn_x, "z": spawn_z },
    }))
}

fn safe_component(value: &str) -> String {
    value
        .chars()
        .map(|char| {
            if char.is_alphanumeric() || char == '-' || char == '_' || char == '.' {
                char
            } else {
                '_'
            }
        })
        .collect()
}

fn marker_file(instance: &str, world_folder: &str) -> PathBuf {
    super::state::launcher_roots()
        .cache_home
        .join("world_markers")
        .join(format!(
            "{}__{}.json",
            safe_component(instance),
            safe_component(world_folder)
        ))
}

/// метки мира: пользовательские точки (хранятся в кэше лаунчера) плюс
/// позиция игрока и кровать из playerdata (для телепорта в игре)
pub fn world_markers_get(request: &Value) -> Result<Value, String> {
    let (instance_path, world, world_folder) = request_world(request)?;
    let name = request
        .get("instance")
        .and_then(Value::as_str)
        .unwrap_or_default();
    let markers = fs::read_to_string(marker_file(name, &world_folder))
        .ok()
        .and_then(|text| serde_json::from_str::<Value>(&text).ok())
        .and_then(|value| value.get("markers").cloned())
        .unwrap_or_else(|| json!([]));
    let mut player = Value::Null;
    let mut bed = Value::Null;
    if let Ok(entries) = fs::read_dir(world.join("playerdata")) {
        if let Some(path) = entries.flatten().map(|entry| entry.path()).min() {
            if let Ok(raw) = fs::read(&path) {
                if let Ok(root) = decode_nbt_bytes(&raw) {
                    let pos: Vec<f64> = root
                        .get("Pos")
                        .and_then(Value::as_array)
                        .map(|items| items.iter().filter_map(Value::as_f64).collect())
                        .unwrap_or_default();
                    if pos.len() == 3 {
                        player = json!({
                            "x": pos[0] as i64,
                            "y": pos[1] as i64,
                            "z": pos[2] as i64,
                        });
                    }
                    let spawn_x = root.get("SpawnX").and_then(Value::as_i64);
                    let spawn_y = root.get("SpawnY").and_then(Value::as_i64);
                    let spawn_z = root.get("SpawnZ").and_then(Value::as_i64);
                    if let (Some(sx), Some(sy), Some(sz)) = (spawn_x, spawn_y, spawn_z) {
                        bed = json!({ "x": sx, "y": sy, "z": sz });
                    }
                }
            }
        }
    }
    Ok(json!({
        "markers": markers,
        "player": player,
        "bed": bed,
        "world": world_folder,
        "_instance_dir": instance_path.to_string_lossy(),
    }))
}

pub fn world_markers_set(request: &Value) -> Result<Value, String> {
    let (_instance_path, _world, world_folder) = request_world(request)?;
    let name = request
        .get("instance")
        .and_then(Value::as_str)
        .unwrap_or_default();
    let markers = request.get("markers").cloned().unwrap_or_else(|| json!([]));
    let count = markers.as_array().map(|items| items.len()).unwrap_or(0);
    let path = marker_file(name, &world_folder);
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)
            .map_err(|error| format!("Не удалось создать каталог меток: {error}"))?;
    }
    fs::write(
        &path,
        serde_json::to_vec_pretty(&json!({ "markers": markers }))
            .map_err(|error| format!("Метки не сериализуются: {error}"))?,
    )
    .map_err(|error| format!("Метки не сохраняются: {error}"))?;
    Ok(json!({ "saved": true, "count": count }))
}
