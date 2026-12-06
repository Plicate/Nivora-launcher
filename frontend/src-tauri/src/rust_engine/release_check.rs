// проверка обновлений через GitHub Releases
use std::path::Path;

use serde_json::{json, Value};
use sha2::{Digest, Sha256};

use super::constants::{APP_VERSION, GITHUB_RELEASES_API_URL, GITHUB_RELEASES_PAGE_URL};

const MAX_RELEASE_ASSETS: usize = 12;
const MAX_RELEASE_NOTES: usize = 4000;

fn app_version_key(version: &str) -> (u64, u64, u64) {
    let trimmed = version.trim();
    let stripped = trimmed
        .strip_prefix('v')
        .or_else(|| trimmed.strip_prefix('V'))
        .unwrap_or(trimmed);
    // отбрасываем prerelease и build-суффиксы
    let base = stripped.split(['-', '+']).next().unwrap_or(stripped);
    let mut parts = base.split('.');
    let major = parts
        .next()
        .and_then(|value| value.parse().ok())
        .unwrap_or(0);
    let minor = parts
        .next()
        .and_then(|value| value.parse().ok())
        .unwrap_or(0);
    let patch = parts
        .next()
        .and_then(|value| value.parse().ok())
        .unwrap_or(0);
    // учитываем только три числовых сегмента версии
    (major, minor, patch)
}

pub(crate) fn is_newer_version(candidate: &str, current: &str) -> bool {
    app_version_key(candidate) > app_version_key(current)
}

fn sha256_hex(bytes: &[u8]) -> String {
    let digest = Sha256::digest(bytes);
    let mut text = String::with_capacity(digest.len() * 2);
    for byte in digest {
        text.push_str(&format!("{byte:02x}"));
    }
    text
}

/// как эта сборка умеет обновляться: pacman/rpm/deb (пакет ставится через
/// pkexec), installer (Windows: тихая установка setup-файла) или none
fn package_channel() -> &'static str {
    if cfg!(target_os = "windows") {
        return "installer";
    }
    if !cfg!(target_os = "linux") {
        return "none";
    }
    if std::env::var_os("APPIMAGE").is_some() {
        return "none";
    }
    if Path::new("/usr/bin/pacman").exists() {
        return "pacman";
    }
    if Path::new("/usr/bin/rpm").exists() {
        return "rpm";
    }
    if Path::new("/usr/bin/dpkg").exists() {
        return "deb";
    }
    "none"
}

fn channel_package_suffix(channel: &str) -> &'static str {
    match channel {
        "pacman" => ".pkg.tar.zst",
        "rpm" => ".rpm",
        "deb" => ".deb",
        "installer" => "-setup.exe",
        _ => "",
    }
}

fn command_exists(command: &str) -> bool {
    std::process::Command::new("sh")
        .args(["-c", &format!("command -v {command} >/dev/null 2>&1")])
        .status()
        .map(|status| status.success())
        .unwrap_or(false)
}

fn extract_sha256_token(line: &str) -> Option<(usize, String)> {
    let characters: Vec<char> = line.chars().collect();
    let mut run_start: Option<usize> = None;
    let mut run_length = 0usize;
    for (index, character) in characters.iter().enumerate() {
        if character.is_ascii_hexdigit() {
            if run_length == 0 {
                run_start = Some(index);
            }
            run_length += 1;
            if run_length == 64 {
                let next_is_hex = characters
                    .get(index + 1)
                    .map(|next| next.is_ascii_hexdigit())
                    .unwrap_or(false);
                if !next_is_hex {
                    let token: String = characters[run_start.unwrap_or(0)..=index].iter().collect();
                    return Some((run_start.unwrap_or(0), token.to_lowercase()));
                }
            }
        } else {
            run_length = 0;
        }
    }
    None
}

/// контрольные суммы из описания релиза: `<64hex>  <файл>` или
/// `sha256 <файл> = <64hex>`
fn parse_checksums(notes: &str) -> Vec<(String, String)> {
    let mut checksums: Vec<(String, String)> = Vec::new();
    for line in notes.lines() {
        let Some((position, token)) = extract_sha256_token(line) else {
            continue;
        };
        let mut rest = String::with_capacity(line.len());
        rest.push_str(&line[..position]);
        rest.push(' ');
        rest.push_str(&line[position + token.len()..]);
        let rest = rest.to_lowercase().replace("sha256", " ");
        let mut name: Option<String> = None;
        for word in rest.split(['=', ':', ',', '(', ')']) {
            for candidate in word.split_whitespace() {
                let trimmed = candidate.trim_start_matches('*').trim();
                if trimmed.contains('.') {
                    name = Some(trimmed.rsplit('/').next().unwrap_or(trimmed).to_owned());
                }
            }
        }
        if let Some(name) = name {
            checksums.push((name, token));
        }
    }
    checksums
}

/// пакет под текущий канал обновления; контрольная сумма берётся из
/// описания релиза или из файла <имя пакета>.sha256 рядом с пакетом
fn select_install_asset(assets: &[Value], channel: &str) -> Option<(Value, String)> {
    let suffix = channel_package_suffix(channel);
    if suffix.is_empty() {
        return None;
    }
    for asset in assets {
        let name = asset.get("name").and_then(Value::as_str).unwrap_or("");
        if !name.to_lowercase().ends_with(suffix) {
            continue;
        }
        let url = asset.get("url").and_then(Value::as_str).unwrap_or("");
        if url.is_empty() {
            continue;
        }
        let sidecar_name = format!("{name}.sha256");
        let sidecar_url = assets
            .iter()
            .find(|candidate| {
                candidate
                    .get("name")
                    .and_then(Value::as_str)
                    .map(|value| value == sidecar_name)
                    .unwrap_or(false)
            })
            .and_then(|item| item.get("url").and_then(Value::as_str))
            .unwrap_or("")
            .to_owned();
        return Some((json!({ "name": name, "url": url }), sidecar_url));
    }
    None
}

fn resolve_sha256(
    http: &super::net::HttpClient,
    name: &str,
    notes: &str,
    sidecar_url: &str,
) -> String {
    let name_lower = name.to_lowercase();
    if let Some((_, hash)) = parse_checksums(notes)
        .into_iter()
        .find(|(item_name, _)| *item_name == name_lower)
    {
        return hash;
    }
    if sidecar_url.is_empty() {
        return String::new();
    }
    let sidecar_path = std::env::temp_dir().join(format!("nivora-{name_lower}.sha256"));
    let _ = std::fs::remove_file(&sidecar_path);
    if http
        .download(
            sidecar_url,
            &sidecar_path,
            None,
            None,
            None,
            None,
            None,
            None,
            None,
        )
        .is_err()
    {
        return String::new();
    }
    let hash = std::fs::read_to_string(&sidecar_path)
        .ok()
        .and_then(|text| {
            parse_checksums(&text)
                .into_iter()
                .next()
                .map(|(_, hash)| hash)
        })
        .unwrap_or_default();
    let _ = std::fs::remove_file(&sidecar_path);
    hash
}

/// установка обновления: пакет скачивается, проверяется по sha256 из релиза
/// и ставится через pkexec (Linux) или тихим установщиком (Windows)
pub fn install_remote_release(request: &Value) -> Result<Value, String> {
    let channel = package_channel();
    if channel == "none" {
        return Err("Эта сборка не поддерживает автоматическую установку обновления — скачайте пакет со страницы релизов".to_owned());
    }
    let operation_id = request
        .get("operation_id")
        .and_then(Value::as_str)
        .unwrap_or("");
    let url = request
        .get("url")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|value| !value.is_empty())
        .ok_or_else(|| "Не указан адрес пакета обновления".to_owned())?;
    if !url.starts_with("https://") {
        return Err("Пакет обновления можно скачивать только по https".to_owned());
    }
    let expected = request
        .get("sha256")
        .and_then(Value::as_str)
        .map(str::trim)
        .unwrap_or("")
        .to_lowercase();
    if expected.len() != 64 || !expected.chars().all(|c| c.is_ascii_hexdigit()) {
        return Err("У релиза нет контрольной суммы sha256 для этого пакета — обновите лаунчер вручную со страницы релизов".to_owned());
    }
    let file_name = url.rsplit('/').next().unwrap_or_default();
    let suffix = channel_package_suffix(channel);
    if file_name.is_empty() || !file_name.to_lowercase().ends_with(suffix) {
        return Err("Адрес не указывает на пакет обновления лаунчера".to_owned());
    }
    let temp_dir = std::env::temp_dir().join("nivora-launcher-update");
    let destination = temp_dir.join(file_name);
    let config = super::config::ConfigStore::load()?;
    let http = super::net::client_from_settings(config.settings(), operation_id)?;
    super::events::emit_status("Загружаю пакет обновления лаунчера…");
    let _ = std::fs::remove_file(&destination);
    let _ = std::fs::create_dir_all(&temp_dir);
    http.download(url, &destination, None, None, None, None, None, None, None)?;
    super::events::emit_status("Проверяю контрольную сумму пакета…");
    let package_bytes = std::fs::read(&destination)
        .map_err(|_| "Не удалось прочитать скачанный пакет обновления".to_owned())?;
    let actual = sha256_hex(&package_bytes);
    if actual != expected {
        let _ = std::fs::remove_file(&destination);
        return Err(format!(
            "Контрольная сумма пакета не совпала: файл повреждён или подменён (ожидалось {expected}, получено {actual})"
        ));
    }
    if channel == "installer" {
        // задержка в скрипте даёт лаунчеру закрыться и освободить исполняемый файл
        let script = temp_dir.join("nivora-update-install.cmd");
        std::fs::write(
            &script,
            format!(
                "@echo off\r\ntimeout /t 2 /nobreak >nul\r\n\"{}\" /S\r\n",
                destination.display()
            ),
        )
        .map_err(|error| format!("Не удалось подготовить тихую установку: {error}"))?;
        std::process::Command::new("cmd")
            .args(["/C", &script.display().to_string()])
            .spawn()
            .map_err(|error| format!("Не удалось запустить установщик обновления: {error}"))?;
        std::process::exit(0);
    }
    if !command_exists("pkexec") {
        return Err("pkexec не найден: невозможно запросить пароль администратора, установите пакет вручную со страницы релизов".to_owned());
    }
    super::events::emit_status("Устанавливаю пакет обновления: подтвердите пароль администратора…");
    let exit = match channel {
        "rpm" => std::process::Command::new("pkexec")
            .arg("rpm")
            .args(["-U", "--quiet"])
            .arg(&destination)
            .status(),
        "deb" => std::process::Command::new("pkexec")
            .arg("dpkg")
            .arg("-i")
            .arg(&destination)
            .status(),
        _ => std::process::Command::new("pkexec")
            .arg("pacman")
            .args(["-U", "--noconfirm"])
            .arg(&destination)
            .status(),
    }
    .map_err(|error| format!("Не удалось запустить установку пакета: {error}"))?;
    if !exit.success() {
        return Err("Установка пакета обновления отменена или завершилась ошибкой".to_owned());
    }
    let _ = std::fs::remove_file(&destination);
    Ok(json!({
        "installed": true,
        "version": request.get("version").and_then(Value::as_str).unwrap_or(""),
        "relaunch": true,
    }))
}

pub fn check_remote_release(request: &Value) -> Result<Value, String> {
    let operation_id = request
        .get("operation_id")
        .and_then(Value::as_str)
        .unwrap_or("");
    let config = super::config::ConfigStore::load()?;
    let http = super::net::client_from_settings(config.settings(), operation_id)?;
    let payload = http
        .get_json(
            GITHUB_RELEASES_API_URL,
            Some(&[(
                "Accept".to_owned(),
                "application/vnd.github+json".to_owned(),
            )]),
        )
        .map_err(|error| format!("GitHub не ответил: {error}"))?;
    let tag = payload
        .get("tag_name")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|value| !value.is_empty())
        .ok_or_else(|| "GitHub вернул некорректный ответ о последнем релизе".to_owned())?;
    let version = tag.trim_start_matches(['v', 'V']).to_owned();
    let release_url = payload
        .get("html_url")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|value| !value.is_empty())
        .unwrap_or(GITHUB_RELEASES_PAGE_URL);
    let mut assets: Vec<Value> = Vec::new();
    if let Some(items) = payload.get("assets").and_then(Value::as_array) {
        for asset in items {
            let name = asset
                .get("name")
                .and_then(Value::as_str)
                .map(str::trim)
                .unwrap_or("");
            let url = asset
                .get("browser_download_url")
                .and_then(Value::as_str)
                .map(str::trim)
                .unwrap_or("");
            if !name.is_empty() && !url.is_empty() {
                assets.push(json!({ "name": name, "url": url }));
            }
        }
    }
    assets.truncate(MAX_RELEASE_ASSETS);
    let notes: String = payload
        .get("body")
        .and_then(Value::as_str)
        .unwrap_or("")
        .chars()
        .take(MAX_RELEASE_NOTES)
        .collect();
    let channel = package_channel();
    let install_asset = select_install_asset(&assets, channel).map(|(asset, sidecar_url)| {
        let name = asset.get("name").and_then(Value::as_str).unwrap_or("");
        let sha256 = resolve_sha256(&http, name, &notes, &sidecar_url);
        json!({
            "name": name,
            "url": asset.get("url").and_then(Value::as_str).unwrap_or(""),
            "sha256": sha256,
        })
    });
    Ok(json!({
        "update_available": is_newer_version(&version, APP_VERSION),
        "latest_version": version,
        "current_version": APP_VERSION,
        "release_url": release_url,
        "published_at": payload.get("published_at").and_then(Value::as_str).unwrap_or(""),
        "notes": notes,
        "assets": assets,
        "install_asset": install_asset,
        "package_channel": channel,
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn version_keys_match_python_semantics() {
        assert_eq!(app_version_key("1.1"), (1, 1, 0));
        assert_eq!(app_version_key("v1.1.0"), (1, 1, 0));
        assert_eq!(app_version_key("1.0.3-1"), (1, 0, 3));
        assert_eq!(app_version_key("мусор"), (0, 0, 0));
        assert!(is_newer_version("1.2", "1.1.9"));
        assert!(!is_newer_version("1.1.0", "1.1.0"));
        assert!(!is_newer_version("0.9", "1.0"));
    }

    #[test]
    fn sha256_hex_matches_known_digest() {
        assert_eq!(
            sha256_hex(b"abc"),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
    }

    #[test]
    fn checksums_parse_from_release_body() {
        let body = "sha256 nivora-launcher-2.3.1-1-x86_64.pkg.tar.zst = 0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n\
                    fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  Nivora.Launcher_2.3.1_x64-setup.exe\n\
                    без суммы\n";
        let parsed = parse_checksums(body);
        assert_eq!(parsed.len(), 2);
        assert_eq!(
            parsed[0],
            (
                "nivora-launcher-2.3.1-1-x86_64.pkg.tar.zst".to_owned(),
                "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef".to_owned()
            )
        );
        assert_eq!(
            parsed[1],
            (
                "nivora.launcher_2.3.1_x64-setup.exe".to_owned(),
                "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210".to_owned()
            )
        );
    }

    #[test]
    fn install_asset_selects_channel_package() {
        let assets = vec![
            json!({ "name": "Nivora.Launcher_2.3.1_x64-setup.exe", "url": "https://example/setup.exe" }),
            json!({ "name": "nivora-launcher-2.3.1-1-x86_64.pkg.tar.zst", "url": "https://example/pkg" }),
            json!({ "name": "nivora-launcher-2.3.1-1-x86_64.pkg.tar.zst.sha256", "url": "https://example/pkg.sha256" }),
            json!({ "name": "Nivora.Launcher_2.3.1_amd64.deb", "url": "https://example/pkg.deb" }),
        ];
        let (asset, sidecar) = select_install_asset(&assets, "pacman").unwrap();
        assert_eq!(
            asset.get("url").and_then(Value::as_str),
            Some("https://example/pkg")
        );
        assert_eq!(sidecar, "https://example/pkg.sha256");
        let (asset, sidecar) = select_install_asset(&assets, "installer").unwrap();
        assert_eq!(
            asset.get("url").and_then(Value::as_str),
            Some("https://example/setup.exe")
        );
        assert!(sidecar.is_empty());
        let (asset, _) = select_install_asset(&assets, "deb").unwrap();
        assert_eq!(
            asset.get("url").and_then(Value::as_str),
            Some("https://example/pkg.deb")
        );
        assert!(select_install_asset(&assets, "none").is_none());
    }
}
