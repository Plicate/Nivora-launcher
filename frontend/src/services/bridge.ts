import { convertFileSrc, invoke } from '@tauri-apps/api/core'
import { DEFAULT_BUTTON_CUSTOMIZATION } from './buttonCustomization'
import type { FileBrowserListing } from './fileBrowser'
import type { PlicateJoinTarget } from './plicateRates'
import { demoModpacksForCatalog, searchDemoModpacks } from './modpackMockCatalog'
import { listen, type UnlistenFn } from '@tauri-apps/api/event'
import { LAUNCHER_VERSION } from '../version'
import type {
  AccountInfo,
  AutoRepairFix,
  AutoRepairReport,
  AutoRepairResult,
  AnimationSettings,
  AutotuneMode,
  AppState,
  BedrockContentItem,
  BedrockScreenshotItem,
  BedrockVersionsResult,
  BedrockSetupStatus,
  BedrockRuntimeStatus,
  BackendEvent,
  InstanceDetails,
  ModProfilesData,
  InstanceFile,
  InstanceFileReadResult,
  InstanceLog,
  InstanceLogArchive,
  InstanceLogArchiveReadResult,
  InstanceInfo,
  InstanceSettings,
  InstanceVersionsPayload,
  ShaderAnalyzeResult,
  ShaderBenchmarkState,
  LoaderChoice,
  LoaderId,
  ModAuditPrepareResult,
  ModAuditReport,
  ModResult,
  ModpackDependencyRequirements,
  OverlayState,
  PluginManifest,
  ProjectType,
  SettingsInfo,
  CloudFile,
  CloudStatus,
  CatalogSort,
  ClipBufferStatus, ClipSaveResult, RecordingStatus,
  ExternalInstanceCandidate,
  SecurityStatus,
  SkinProfile,
  SkinInfo,
  RemoteReleaseInfo,
  SkinExportResult,
  VersionInfo,
  PluginCatalog,
  ServerConfig,
  ServerCore,
  ServerDetails,
  ServerFile,
  InstanceIconBlock,
  SettingsProfile,
  WorldBackup,
  BackupSchedule,
  SystemMetricsSnapshot,
  ModDependencyGraph,
  CrashReport,
  ResourceUpdate,
  InstanceComparison,
  InstancePortResult,
  PortChangeItem,
  AutotuneResult,
  PluginVerifyResult,
  PluginKeypairResult,
  InstancePin,
  InstanceAsset,
  SafeUpdateResult,
  SafeUpdateSession,
  GitHubPluginDetails,
  GitHubPluginRepository,
  GitHubThemeRepository,
  LauncherThemePreset,
  ThemeArchiveMetadata,
  ServerPluginUpdate,
  ServerPluginResult,
  ServerSnapshot,
  ServerStatus,
  ServerNetworkMapping,
  ServerNetworkReport,
  PluginPermission,
  InstanceUpgradePlan,
  InstanceUpgradeReport,
} from '../types'
import type { PluginFileInfo, PluginNetworkRequest } from '../../../plugins/api'
import type {
  HttpRequest,
  HttpResponse,
  PermissionsSummary,
  ProcessMetricsResponse,
  ProxyRoutePolicy,
  RuntimeInfo,
} from '../../../plugins/api-v3'
import type { PluginServer, PluginServerInput } from '../plugins/api'
import type { RuntimePluginManifest } from '../plugins/runtimeManifest'

interface BackendEnvelope<T> {
  ok: boolean
  data?: T
  error?: string
}

const fallbackSettings: SettingsInfo = {
  game_dir: '~/.local/share/nivora-launcher/game',
  java_path: '',
  security_profile: 'strict',
  security_permissions: ['network:game', 'files:instance', 'desktop:display', 'desktop:audio'],
  memory: '8GiB',
  memory_kib: 8 * 1024 * 1024,
  memory_total_kib: 16 * 1024 * 1024,
  memory_recommended_kib: 8 * 1024 * 1024,
  max_downloads: 8,
  startup_view: 'instances',
  last_view: 'instances',
  remember_last_view: true,
  default_version_filter: 'release',
  default_loader: 'fabric',
  default_account_id: 'auto',
  open_last_instance: true,
  launch_after_install: false,
  auto_refresh_metadata: true,
  metadata_refresh_hours: 6,
  download_timeout_seconds: 30,
  download_retries: 5,
  confirm_destructive_actions: true,
  auto_repair_enabled: true,
  auto_repair_muted: [],
  show_activity_panel: true,
  show_toasts: true,
  minimize_on_launch: false,
  language: null as string | null,
  font_family: 'system',
  file_explorer: 'builtin',
  file_editor: 'builtin',
  keep_logs_days: 14,
  telemetry: false,
  telemetry_endpoint: '',
  keyboard_shortcuts: { open_settings: 'Ctrl+,', refresh: 'Ctrl+R', new_instance: 'Ctrl+N', focus_search: 'Ctrl+K', toggle_activity: 'Ctrl+J' },
  graphics_mode: 'auto',
  launcher_profiles: [{ id: 'default', name: 'По умолчанию', memory: 'auto', java_path: '', graphics_mode: 'auto', account_id: 'auto', window_width: 1280, window_height: 720, fullscreen: false, quick_play_world: '', quick_play_server: '', jvm_arguments: [], game_arguments: [] }],
  active_launcher_profile_id: 'default',
  http_proxy: '',
  download_source: 'auto',
  has_client_id: false,
  developer_mode: false,
  theme: 'dark',
  active_theme_id: 'nivora-dark',
  wallpaper_path: '',
  wallpaper_data: '',
  wallpaper_blur: 12,
  wallpaper_opacity: 34,
  sidebar_texture_data: '',
  accent_color: '#8b653f',
  sidebar_position: 'left',
  sidebar_mode: 'adaptive',
  sidebar_width_mode: 'content',
  sidebar_width: 228,
  sidebar_floating: false,
  sidebar_visibility: 'always',
  animations: 'full',
  animation_settings: {
    page_style: 'fade',
    page_duration_ms: 140,
    surface_duration_ms: 140,
    surface_stagger_ms: 0,
    page_styles: { instances: 'fade', 'instance-settings': 'fade', accounts: 'fade', mods: 'fade', modpacks: 'fade', plugins: 'fade', themes: 'fade', store: 'fade', rates: 'fade', settings: 'fade' },
    page_durations_ms: { instances: 140, 'instance-settings': 140, accounts: 140, mods: 140, modpacks: 140, plugins: 140, themes: 140, store: 140, rates: 140, settings: 140 },
  } as AnimationSettings,
  overlay_settings: {
    enabled: true,
    hotkey_overlay: 'Ctrl+Shift+O',
    hotkey_recording: 'F7',
    show_mods: true,
    show_metrics: true,
    recording_fps: 60,
    recording_quality: 23,
    recording_encoder: 'auto',
    recording_container: 'mp4',
    recording_audio: true,
    position: 'top-left',
    scale: 100,
    opacity: 96,
    compact: false,
    show_clock: true,
    show_system_metrics: true,
    metrics_gpu: true,
    metrics_cpu: true,
    metrics_ram: true,
    metrics_disk: true,
    metrics_temperatures: true,
    system_metrics_display: 'overlay',
    show_chat: true,
    clip_buffer_enabled: true,
    clip_buffer_seconds: 60,
    clip_length_seconds: 15,
    hotkey_clip: 'F8',
  },
  backup_schedule: { enabled: false, interval_hours: 24, keep: 5, destination: 'local' },
  density: 'comfortable',
  instance_layout: 'default',
  ui_scale: 100,
  radius_tokens: { card: 7, button: 8, control: 10, sidebar: 0 },
    page_themes: { instances: 'inherit', 'instance-settings': 'inherit', accounts: 'inherit', mods: 'inherit', modpacks: 'inherit', plugins: 'inherit', themes: 'inherit', store: 'inherit', rates: 'inherit', settings: 'inherit' },
    page_layouts: { instances: 'balanced', 'instance-settings': 'balanced', accounts: 'balanced', mods: 'wide', modpacks: 'wide', plugins: 'wide', themes: 'wide', store: 'wide', rates: 'wide', settings: 'balanced' },
  widget_visibility: { 'instances.workspace': true, 'accounts.status': true, 'mods.context': true },
  color_tokens: {
    accent: '#2f7ff6', accent_strong: '#6aa5ff', background: '#121417', panel: '#1a1d22', panel_raised: '#21252c', panel_soft: '#262b33',
    text: '#f0f3f7', muted: '#8a919e', quiet: '#b9c0cd', border: '#5f6b7d', danger: '#e5484d', success: '#46a758', warning: '#e0a63c', banner_shade: '#121417',
  },
  button_customization: { ...DEFAULT_BUTTON_CUSTOMIZATION, outline: { ...DEFAULT_BUTTON_CUSTOMIZATION.outline }, crop: { ...DEFAULT_BUTTON_CUSTOMIZATION.crop }, labels: { ...DEFAULT_BUTTON_CUSTOMIZATION.labels } },
  instance_groups: ['Ванилла', 'С друзьями', 'Модпаки', 'Серверы'],
  pinned_instance_groups: [],
  login_source: 'microsoft',
  login_api_url: 'https://login.microsoftonline.com/consumers/oauth2/v2.0',
  catalog_source: 'modrinth',
  catalog_api_url: 'https://api.modrinth.com/v2',
  data_source: 'mojang',
  data_api_url: 'https://piston-meta.mojang.com/mc/game/version_manifest_v2.json',
  resource_catalogs: [
    { id: 'modrinth', name: 'Modrinth', kind: 'modrinth', api_url: 'https://api.modrinth.com/v2' },
    { id: 'ftb', name: 'Feed The Beast', kind: 'ftb', api_url: 'https://api.feed-the-beast.com/v1/modpacks/public' },
    { id: 'technic', name: 'Technic', kind: 'technic', api_url: 'https://api.technicpack.net' },
  ],
  active_catalog_id: 'modrinth',
  plugin_catalogs: [
    { id: 'modrinth-plugins', name: 'Modrinth', kind: 'modrinth', api_url: 'https://api.modrinth.com/v2', enabled: true },
    { id: 'spigot', name: 'Spigot', kind: 'spigot', api_url: 'https://api.spiget.org/v2', enabled: true },
    { id: 'hangar', name: 'Hangar', kind: 'hangar', api_url: 'https://hangar.papermc.io/api/v1', enabled: true },
  ],
  active_plugin_catalog_id: 'modrinth-plugins',
  cloud_url: '',
  cloud_username: '',
  cloud_remote_path: 'nivora-launcher',
  cloud_include_accounts: false,
  cloud_last_sync: 0,
  cloud_configured: false,
  custom_fonts: [],
  surface_opacity: 100,
  surface_blur: 0,
  shadow_strength: 0,
}

const fallbackState: AppState = {
  instances: [
    {
      name: 'vanilla-1-21',
      display_name: 'Vanilla 1.21.4',
      running: true,
      description: 'Чистая игра без модов.',
      group: 'Ванилла',
      icon: '',
      banner: '',
      played_seconds: 82_460,
      version_id: '1.21.4',
      minecraft_version: '1.21.4',
      loader: 'vanilla',
      path: '/home/player/.nivora/instances/vanilla-1-21',
      kind: 'client',
      game_edition: 'java',
      tags: ['без модов'],
    },
    {
      name: 'fabric-smp',
      display_name: 'Fabric SMP',
      description: 'Сборка для игры с друзьями: оптимизация, голосовой чат, миникарта.',
      group: 'С друзьями',
      icon: '',
      banner: '',
      played_seconds: 412_300,
      version_id: 'fabric-loader-0.16.9-1.21.1',
      minecraft_version: '1.21.1',
      loader: 'fabric',
      loader_version: '0.16.9',
      path: '/home/player/.nivora/instances/fabric-smp',
      kind: 'client',
      game_edition: 'java',
      tags: ['моды', 'онлайн'],
    },
    {
      name: 'create-above-beyond',
      display_name: 'Create: Above and Beyond',
      description: 'Модпак про автоматизацию и механизмы Create.',
      group: 'Модпаки',
      icon: '',
      banner: '',
      played_seconds: 1_204_800,
      version_id: 'forge-47.3.0',
      minecraft_version: '1.20.1',
      loader: 'forge',
      loader_version: '47.3.0',
      path: '/home/player/.nivora/instances/create-above-beyond',
      kind: 'client',
      game_edition: 'java',
      tags: ['модпак', 'create'],
    },
    {
      name: 'paper-server',
      display_name: 'Домашний сервер',
      description: 'Paper 1.21.1, выживание для своих.',
      group: 'Серверы',
      icon: '',
      banner: '',
      played_seconds: 0,
      version_id: 'paper-1.21.1',
      minecraft_version: '1.21.1',
      loader: 'vanilla',
      path: '/home/player/.nivora/servers/paper-server',
      kind: 'server',
      game_edition: 'java',
      server_core: 'paper',
      server_core_version: '1.21.1',
      server_port: 25565,
      server_eula: true,
      tags: ['выживание'],
    },
    {
      name: 'bedrock-windows',
      display_name: 'Bedrock 1.21',
      description: 'Профиль Bedrock Edition.',
      group: '',
      icon: '',
      banner: '',
      played_seconds: 36_000,
      version_id: 'bedrock-1.21.44',
      minecraft_version: '1.21.44',
      loader: 'vanilla',
      path: '/home/player/.nivora/instances/bedrock-windows',
      kind: 'client',
      game_edition: 'bedrock',
      tags: [],
    },
  ],
  accounts: [
    {
      account_id: 'ms-main',
      kind: 'microsoft',
      username: 'Steve_Player',
      alias: 'Основной',
      display_name: 'Steve_Player',
      expires_at: Date.now() / 1000 + 86_400,
      limit_seconds: 0,
      used_seconds: 0,
      is_default: true,
    },
    {
      account_id: 'offline-debug',
      kind: 'offline',
      username: 'DevTester',
      alias: '',
      display_name: 'DevTester',
      expires_at: 0,
      limit_seconds: 0,
      used_seconds: 0,
      is_default: false,
    },
  ],
  plugins: [],
  server_cores: [
    { id: 'paper', name: 'Paper', family: 'PaperMC', description: 'Быстрое стабильное ядро для Paper API.' },
    { id: 'purpur', name: 'Purpur', family: 'PaperMC', description: 'Paper-совместимое ядро с расширенными настройками.' },
    { id: 'folia', name: 'Folia', family: 'PaperMC', description: 'Региональный параллельный server runtime.' },
    { id: 'spigot', name: 'Spigot', family: 'Bukkit', description: 'Классическое Bukkit-совместимое ядро.' },
    { id: 'leaf', name: 'Leaf', family: 'Paper', description: 'Paper fork с оптимизациями.' },
    { id: 'pufferfish', name: 'Pufferfish', family: 'Paper', description: 'Оптимизированное Paper-совместимое ядро.' },
    { id: 'patina', name: 'Patina', family: 'Paper', description: 'Производительный Paper-based дистрибутив.' },
    { id: 'velocity', name: 'Velocity', family: 'Proxy', description: 'Прокси-ядро для сети серверов.' },
    { id: 'waterfall', name: 'Waterfall', family: 'Proxy', description: 'BungeeCord-совместимое прокси-ядро.' },
    { id: 'fabric', name: 'Fabric', family: 'FabricMC', description: 'Лёгкое модовое ядро с быстрым запуском.' },
    { id: 'forge', name: 'Forge', family: 'MinecraftForge', description: 'Классическое модовое ядро с полным API.' },
    { id: 'custom', name: 'Своё ядро', family: 'Custom', description: 'Загрузите любой server.jar.' },
  ],
  plugin_catalogs: fallbackSettings.plugin_catalogs,
  active_plugin_catalog_id: fallbackSettings.active_plugin_catalog_id,
  settings: fallbackSettings,
  system: { platform: 'Linux', machine: 'x86_64', python: '3.13', session: 'wayland', display: 'preview', nvidia_smi: true },
}

const mockInstanceSettings = new Map<string, InstanceSettings>()

function defaultMockInstanceSettings(): InstanceSettings {
  return {
    memory: 'auto',
    java_path: '',
    graphics_mode: 'auto',
    window_width: 1280,
    window_height: 720,
    fullscreen: false,
    quick_play_world: '',
    quick_play_server: '',
    jvm_arguments: [],
    game_arguments: [],
    jvm_preset: 'none',
    console_colors: { error: '#ff657a', info: '#e6edf7', warning: '#f5c451' },
    security_profile: 'strict',
    security_permissions: ['network:game', 'files:instance', 'desktop:display', 'desktop:audio'],
  }
}

export function inTauri(): boolean {
  return typeof window !== 'undefined' && Boolean(window.__TAURI_INTERNALS__)
}

export const FRONTEND_BUILD_STAMP = 'r42'

function requestTimeout(operation: string): number | undefined {
  if (operation === 'bootstrap') return 30000
  if (operation === 'bedrock_runtime_status') return 60000
  if (operation === 'bedrock_versions') return 120000
  // операция запускается в фоне, состояние проверяется отдельно
  if (operation === 'bedrock_setup_version' || operation === 'bedrock_store_login') return 30000
  if (operation === 'bedrock_setup_status' || operation === 'bedrock_store_login_status' || operation === 'bedrock_setup_cancel') return 15000
  if (operation === 'bedrock_create_instance') return 120000
  if (operation === 'bedrock_content_import') return 10 * 60 * 1000
  if (operation === 'server_restart') return 180000
  if (operation === 'skin_profile' || operation === 'server_network_diagnose' || operation === 'server_network_open') return 120000
  if (operation === 'server_network_close' || operation === 'server_network_prepare') return 30000
  if (operation === 'java_autoinstall') return 15 * 60 * 1000
  if (operation === 'instance_world_preview') return 2 * 60 * 1000
  if (operation === 'instance_advancements' || operation === 'instance_prewarm') return 30000
  if (operation === 'versions' || operation === 'loader_choices' || operation === 'skins_list' || operation === 'java_options' || operation === 'java_validate' || operation === 'microsoft_login_status') return 30000
  if (operation === 'instance_details' || operation === 'instance_log' || operation === 'instance_file_list' || operation === 'instance_file_read' || operation === 'instance_file_write' || operation === 'instance_file_mkdir' || operation === 'instance_file_delete' || operation === 'instance_log_archives' || operation === 'instance_log_archive_read' || operation === 'instance_versions' || operation === 'shader_analyze' || operation === 'shader_benchmark_status' || operation === 'graphics_diagnostics' || operation === 'server_details' || operation === 'server_log') return 15000
  if (operation === 'external_instances_scan') return 30000
  if (operation === 'external_instance_import') return 2 * 60 * 1000
  if (operation === 'server_plugin_search' || operation === 'server_plugin_details' || operation === 'server_plugin_updates' || operation === 'server_core_versions' || operation === 'mods_details' || operation === 'mods_check_updates') return 30000
  // без срока ожидания зависший поиск оставит индикатор загрузки навсегда
  if (operation === 'mods_search') return 60000
  if (operation === 'login_microsoft') return 15 * 60 * 1000
  if (operation === 'instance_file_upload') return 30000
  if (operation === 'overlay_state') return 20000
  if (operation === 'recording_start' || operation === 'recording_stop') return 45000
  if (operation === 'recording_status') return 15000
  if (operation === 'clip_buffer_start' || operation === 'clip_buffer_stop') return 45000
  if (operation === 'clip_buffer_status') return 15000
  if (operation === 'clip_save') return 30000
  if (operation === 'server_plugin_install' || operation === 'server_plugin_update' || operation === 'server_file_upload' || operation === 'server_upload_core' || operation === 'server_core_download' || operation === 'mods_update') return 10 * 60 * 1000
  if (operation === 'world_import_chunk' || operation === 'world_import_begin' || operation === 'world_import_cancel' || operation === 'mods_remove_files') return 2 * 60 * 1000
  if (operation === 'world_import_finish') return 20 * 60 * 1000
  if (operation === 'mod_audit_prepare') return 5 * 60 * 1000
  if (operation === 'mod_audit_accept') return 30 * 60 * 1000
  // экспорт читает манифесты JAR и может занять время на больших сборках
  if (operation === 'instance_shortcut_status' || operation === 'instance_shortcut_create' || operation === 'instance_shortcut_remove') return 15000
  if (operation === 'shortcut_take_launch_request' || operation === 'shortcut_take_join_request') return 10000
  if (operation === 'instance_mod_list_export') return 60000
  // сравнение и автонастройка читают манифесты JAR двух каталогов
  if (operation === 'instance_compare') return 120000
  if (operation === 'instance_autotune') return 120000
  // бенчмарк крутит процессор, память и растеризацию несколько секунд
  if (operation === 'benchmark_run') return 30000
  // упаковка и проверка подписи могут занять время на больших проектах
  if (operation === 'plugin_dev_pack') return 120000
  if (operation === 'plugin_dev_verify') return 60000
  if (operation === 'instance_port_changes') return 5 * 60 * 1000
  if (operation === 'instance_pins_get' || operation === 'instance_pin_toggle') return 15000
  if (operation === 'mods_update_all_safe' || operation === 'mods_update_rollback') return 15 * 60 * 1000
  if (operation === 'mods_update_sessions') return 15000
  return undefined
}

const activeOperationIds = new Set<string>()

function operationId(): string {
  if (typeof crypto !== 'undefined' && typeof crypto.randomUUID === 'function') return crypto.randomUUID()
  return `operation-${Date.now()}-${Math.random().toString(16).slice(2)}`
}

function abortError(): Error {
  const error = new Error('Backend request aborted')
  error.name = 'AbortError'
  return error
}

async function invokeBackend<T>(body: Record<string, unknown>, timeout: number | undefined, signal?: AbortSignal): Promise<T> {
  if (signal?.aborted) throw abortError()
  const pending = invoke<T>('backend_call', { request: body })
  let timer: number | undefined
  let abortListener: (() => void) | undefined
  const requests: Promise<T>[] = [pending]
  if (timeout) {
    requests.push(new Promise<never>((_, reject) => {
      timer = window.setTimeout(() => {
        const id = typeof body.operation_id === 'string' ? body.operation_id : ''
        if (id && inTauri()) void invoke('cancel_operation', { operationId: id }).catch(() => undefined)
        reject(new Error(`Backend timeout: ${String(body.operation)}`))
      }, timeout)
    }))
  }
  if (signal) {
    requests.push(new Promise<never>((_, reject) => {
      abortListener = () => {
        const id = typeof body.operation_id === 'string' ? body.operation_id : ''
        if (id && inTauri()) void invoke('cancel_operation', { operationId: id }).catch(() => undefined)
        reject(abortError())
      }
      signal.addEventListener('abort', abortListener, { once: true })
    }))
  }
  try {
    return await Promise.race(requests)
  } finally {
    if (timer) window.clearTimeout(timer)
    if (abortListener) signal?.removeEventListener('abort', abortListener)
  }
}

export interface BenchmarkResult {
  ok: boolean
  at: number
  instance: string
  version: string
  secs: number
  autojoin: boolean
  avg_fps: number
  p1_low: number
  min_fps: number
  frames: number
  cpu_avg?: number
  rss_mb?: number
  gpu_avg?: number
  heap_peak?: number
  gc_count?: number
  gc_ms?: number
  threads_max?: number
  load_ms?: number
  init_ms?: number
  mods_loaded?: number
  world_opened?: boolean
  loader: string
  verdict: string
  degraded?: string
  notes?: string[]
}

export interface BenchmarkStart {
  started: boolean
  run_id: string
  autojoin: boolean
  secs: number
}

export interface BenchmarkStatus {
  running: boolean
  run_id?: string
  instance?: string
  version?: string
  stage?: string
  detail?: string
  elapsed?: number
  secs?: number
  autojoin?: boolean
  fps?: number
  fav?: number
  cpu?: number
  rss?: number
  gpu?: number
  heap?: number
  samples?: Array<[number, number]>
  result?: BenchmarkResult | null
  error?: string | null
}

export interface BenchmarkComparison {
  a: BenchmarkResult
  b: BenchmarkResult
  delta: Record<string, number>
}

async function request<T>(operation: string, payload: Record<string, unknown> = {}, signal?: AbortSignal, requestedOperationId?: string): Promise<T> {
  if (signal?.aborted) throw abortError()
  const id = requestedOperationId ?? operationId()
  activeOperationIds.add(id)
  const body = { operation, operation_id: id, ...payload }
  try {
    if (inTauri()) {
      let response: BackendEnvelope<T>
      try {
        response = await invokeBackend<BackendEnvelope<T>>(body, requestTimeout(operation), signal)
      } catch (error) {
        const message = error instanceof Error ? error.message : typeof error === 'string' ? error : JSON.stringify(error)
        throw new Error(message || 'Backend request failed')
      }
      if (!response.ok) {
        throw new Error(response.error || 'Backend request failed')
      }
      return response.data as T
    }
    return mockRequest<T>(operation, payload)
  } finally {
    activeOperationIds.delete(id)
  }
}

const mockThemes: LauncherThemePreset[] = []

// текстуры граней для предпросмотра собираются в blockIcon.ts
const mockBlockPalette: Array<{ id: string; name: string; top: string; side: string }> = [
  { id: 'grass_block', name: 'Трава', top: '#5da53f', side: '#7a5433' },
  { id: 'stone', name: 'Камень', top: '#7d7d7d', side: '#757575' },
  { id: 'dirt', name: 'Земля', top: '#8a6042', side: '#8a6042' },
  { id: 'cobblestone', name: 'Булыжник', top: '#6f6f6f', side: '#686868' },
  { id: 'oak_planks', name: 'Дубовые доски', top: '#b08a4f', side: '#a37f47' },
  { id: 'sand', name: 'Песок', top: '#e3d8a4', side: '#ddd1a0' },
  { id: 'glass', name: 'Стекло', top: '#c4e4ec', side: '#b7dbe4' },
  { id: 'iron_block', name: 'Железный блок', top: '#d8d8d8', side: '#c9c9c9' },
  { id: 'gold_block', name: 'Золотой блок', top: '#f5d43c', side: '#ecc431' },
  { id: 'diamond_block', name: 'Алмазный блок', top: '#62d9d6', side: '#54c9c6' },
  { id: 'obsidian', name: 'Обсидиан', top: '#241a33', side: '#1d1428' },
  { id: 'netherrack', name: 'Адский камень', top: '#6e3230', side: '#652d2b' },
  { id: 'glowstone', name: 'Светокамень', top: '#d8a44a', side: '#c8963f' },
  { id: 'tnt', name: 'ТНТ', top: '#c43324', side: '#b02d20' },
  { id: 'bookshelf', name: 'Книжная полка', top: '#a97f49', side: '#8a683c' },
  { id: 'crafting_table', name: 'Верстак', top: '#9a7443', side: '#7d5f36' },
]

let mockBlockCache: InstanceIconBlock[] | null = null

function mockFlatTexture(color: string, seed: number): string {
  const canvas = document.createElement('canvas')
  canvas.width = 16
  canvas.height = 16
  const ctx = canvas.getContext('2d')
  if (!ctx) return ''
  ctx.fillStyle = color
  ctx.fillRect(0, 0, 16, 16)
  let state = seed * 2654435761
  for (let dot = 0; dot < 60; dot += 1) {
    state = (state * 1103515245 + 12345) % 2147483648
    const x = state % 16
    state = (state * 1103515245 + 12345) % 2147483648
    const y = state % 16
    state = (state * 1103515245 + 12345) % 2147483648
    ctx.fillStyle = state % 2 ? 'rgba(255, 255, 255, .08)' : 'rgba(0, 0, 0, .1)'
    ctx.fillRect(x, y, 1, 1)
  }
  return canvas.toDataURL('image/png')
}

function mockIsoBlocks(): InstanceIconBlock[] {
  if (mockBlockCache) return mockBlockCache
  mockBlockCache = mockBlockPalette.map((block, index) => {
    const top = mockFlatTexture(block.top, index * 3 + 3)
    const side = mockFlatTexture(block.side, index * 5 + 5)
    const entry: InstanceIconBlock = { id: block.id, name: block.name, data_url: side, top_data_url: top }
    if (top !== side) entry.side_data_url = side
    return entry
  })
  return mockBlockCache
}

const MOCK_FS_ROOT = '/home/player'
function encodeBytesBase64(bytes: Uint8Array): string {
  let binary = ''
  for (let offset = 0; offset < bytes.length; offset += 0x8000) binary += String.fromCharCode(...bytes.subarray(offset, offset + 0x8000))
  return window.btoa(binary)
}

const mockFsDirs = [
  MOCK_FS_ROOT,
  `${MOCK_FS_ROOT}/.nivora`,
  `${MOCK_FS_ROOT}/.nivora/instances`,
  `${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21`,
  `${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/mods`,
  `${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/config`,
  `${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/saves`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/saves`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/exports`,
  `${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/backups`,
]
const mockFsData = new Map<string, string>([
  [`${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/mods/sodium.jar`, 'PK stub jar sodium'],
  [`${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/mods/iris.jar`, 'PK stub jar iris'],
  [`${MOCK_FS_ROOT}/.nivora/instances/vanilla-1-21/options.txt`, 'music:0.5\nrenderDistance:12\n'],
  [`${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods/sodium.jar`, 'PK stub jar sodium'],
  [`${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods/iris.jar`, 'PK stub jar iris'],
  [`${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods/fabric-api.jar`, 'PK stub jar fabric-api'],
  [`${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods/old-tweaks.jar.disabled`, 'PK stub jar old-tweaks'],
  [`${MOCK_FS_ROOT}/.local/share/nivora-launcher/game/instances/vanilla-1-21/exports/mods.md`, '# Mods: vanilla-1-21\n- Sodium 0.6.0\n- Iris 1.8.0\n'],
])

export const mockFileSystemAvailable = typeof window !== 'undefined' && !inTauri()

function mockFsPath(path: string): string {
  const parts: string[] = []
  for (const part of path.replace(/\\/g, '/').split('/')) {
    if (!part || part === '.') continue
    if (part === '..') parts.pop()
    else parts.push(part)
  }
  return `/${parts.join('/')}`
}

function mockFsExists(path: string): boolean {
  const normalized = mockFsPath(path)
  return mockFsDirs.includes(normalized) || mockFsData.has(normalized)
}

function mockFsBrowse(path?: string): FileBrowserListing {
  const current = mockFsPath(path || MOCK_FS_ROOT)
  const prefix = `${current}/`
  const entries = new Map<string, { name: string; kind: 'dir' | 'file'; size: number | null; modified_at: number | null }>()
  for (const dir of mockFsDirs) {
    if (!dir.startsWith(prefix)) continue
    const segment = dir.slice(prefix.length).split('/')[0]
    if (segment) entries.set(segment, { name: segment, kind: 'dir', size: null, modified_at: Math.floor(Date.now() / 1000) - 86400 })
  }
  for (const [file, data] of mockFsData) {
    if (!file.startsWith(prefix)) continue
    const rest = file.slice(prefix.length)
    if (rest.includes('/')) continue
    entries.set(rest, { name: rest, kind: 'file', size: new TextEncoder().encode(data).length, modified_at: Math.floor(Date.now() / 1000) - 3600 })
  }
  const parent = current === MOCK_FS_ROOT ? null : current.replace(/\/[^/]*$/, '') || MOCK_FS_ROOT
  return {
    path: current,
    parent,
    root: { label: 'Дом', path: MOCK_FS_ROOT },
    roots: [{ label: 'Дом', path: MOCK_FS_ROOT }],
    entries: [...entries.values()].sort((a, b) => (a.kind === b.kind ? a.name.localeCompare(b.name) : a.kind === 'dir' ? -1 : 1)),
  }
}

const MOCK_MODRINTH_HITS: ModResult[] = [
  { project_id: 'cloth-config', title: 'Cloth Config API', author: 'shedaniel', description: 'Configuration Library for Minecraft Mods', downloads: 183927705, follows: 1264, categories: ['fabric', 'forge', 'neoforge', 'library'], display_categories: ['library'], client_side: 'required', server_side: 'required', project_type: 'mod' },
  { project_id: 'falling-leaves', title: 'Falling Leaves', author: 'Fourmisain', description: 'Adds a neat little particle effect to leaf blocks', downloads: 28110533, follows: 5892, categories: ['decoration', 'fabric'], display_categories: ['decoration'], client_side: 'required', server_side: 'unsupported', project_type: 'mod' },
  { project_id: 'sodium', title: 'Sodium', author: 'jellysquid3_', description: 'Modern rendering engine with great performance.', downloads: 62103451, follows: 12480, categories: ['fabric', 'optimization'], display_categories: ['optimization'], client_side: 'required', server_side: 'optional', project_type: 'mod' },
  { project_id: 'lithium', title: 'Lithium', author: 'jellysquid3_', description: 'No-frills generalized optimization patches.', downloads: 15400877, follows: 8031, categories: ['fabric', 'optimization'], display_categories: ['optimization'], client_side: 'optional', server_side: 'required', project_type: 'mod' },
  { project_id: 'fabulously-optimized', title: 'Fabulously Optimized', author: 'robotkoer', description: 'A lightweight modpack with performance and quality-of-life fixes.', downloads: 8921456, follows: 3015, categories: ['fabric', 'optimization', 'utility'], display_categories: ['optimization', 'utility'], client_side: 'required', server_side: 'unsupported', project_type: 'modpack' },
  { project_id: 'waystones', title: 'Waystones', author: 'BlayTheNinth', description: 'Set up waystones and travel between them.', downloads: 643510, follows: 892, categories: ['forge', 'neoforge', 'fabric', 'transport'], display_categories: ['transport'], client_side: 'required', server_side: 'required', project_type: 'mod' },
]

function rejectBrowserPreviewOperation(feature: string): never {
  throw new Error(`Операция «${feature}» недоступна в браузерном предпросмотре; используйте desktop launcher.`)
}

function mockInstanceUpgradePlan(payload: Record<string, unknown>): InstanceUpgradePlan {
  const target = String(payload.version ?? '1.21.10')
  return {
    current: {
      version: '1.21.4',
      version_id: '1.21.4',
      loader: 'fabric',
      loader_title: 'Fabric Loader',
      loader_version: '0.16.9',
      java: 21,
    },
    target: {
      version: target,
      loader: String(payload.loader ?? 'fabric'),
      loader_title: 'Fabric Loader',
      loader_version: String(payload.loader_version ?? ''),
      java: 21,
    },
    direction: 'upgrade',
    no_changes: false,
    worlds: {
      count: 2,
      size_bytes: 314572800,
      list: [
        { name: 'Новый мир', size_bytes: 209715200 },
        { name: 'creative-flat', size_bytes: 104857600 },
      ],
    },
    mods: {
      active: 5,
      disabled: 1,
      ok: [
        { file: 'fabric-api-0.100.0.jar', mod_id: 'fabric-api', title: 'Fabric API', version: '0.100.0', loader: 'fabric', reason: '' },
        { file: 'sodium-0.6.0.jar', mod_id: 'sodium', title: 'Sodium', version: '0.6.0', loader: 'fabric', reason: '' },
      ],
      incompatible: [
        { file: 'lithium-0.13.1.jar', mod_id: 'lithium', title: 'Lithium', version: '0.13.1', loader: 'fabric', reason: 'поддерживает ~1.21.4' },
      ],
      unknown: [
        { file: 'custom-tweaks.jar', mod_id: 'custom-tweaks', title: 'Custom Tweaks', version: '1.2', loader: 'fabric', reason: 'мод не заявляет поддерживаемую версию Minecraft' },
      ],
    },
    resources: {
      resourcepacks: ['faithful-32x.zip'],
      shaders: ['complementary.zip'],
      datapacks: 2,
    },
    steps: [
      'Создаётся резервная копия всех миров экземпляра.',
      '1 несовместимых мод(ов) переносятся в папку карантина внутри экземпляра, файлы не удаляются.',
      `Скачиваются файлы версии ${target} и Fabric Loader.`,
      'Миры, моды, конфиги, ресурспаки и шейдеры остаются на месте без изменений.',
      'Старые файлы версии остаются в папке versions: откат возможен вручную.',
    ],
    warnings: [
      '1 мод(ов) не заявляют поддерживаемую версию: их совместимость стоит проверить вручную.',
      'В мирах найдено датапаков: 2. После обновления игры они могут требовать обновления формата.',
    ],
  }
}

function mockInstanceUpgradeApply(payload: Record<string, unknown>): InstanceUpgradeReport {
  return {
    version_id: String(payload.version ?? '1.21.10'),
    minecraft_version: String(payload.version ?? '1.21.10'),
    instance_dir: '/home/player/.local/share/nivora-launcher/game/instances/vanilla-1-21',
    moved_mods: ['lithium-0.13.1.jar'],
    quarantine_dir: '/home/player/.local/share/nivora-launcher/game/instances/vanilla-1-21/mods_incompatible_upgrade-1732000000',
    backup: { backup_id: '1732000000-upgrade', size_bytes: 31457280, files: 214, path: '' },
    warnings: [],
    instances: structuredClone(fallbackState.instances as InstanceInfo[]),
  }
}

const mockModDisabled = new Set<string>(['mods/old-tweaks.jar.disabled'])
const mockModProfiles: { active: string; profiles: Array<{ name: string; created: number; mods: Array<{ file: string; enabled: boolean }> }> } = {
  active: '',
  profiles: [
    {
      name: 'Игровой',
      created: Date.now() - 86_400_000,
      mods: [
        { file: 'sodium.jar', enabled: true },
        { file: 'iris.jar', enabled: true },
        { file: 'fabric-api.jar', enabled: true },
        { file: 'old-tweaks.jar', enabled: false },
      ],
    },
  ],
}

function mockProfileSummaries() {
  return mockModProfiles.profiles.map((profile) => ({
    name: profile.name,
    created: profile.created,
    count: profile.mods.length,
    enabled_count: profile.mods.filter((mod) => mod.enabled).length,
  }))
}

function mockInstanceMods(): InstanceAsset[] {
  return [
    { name: 'sodium.jar', display_name: 'Sodium', path: 'mods/sodium.jar', size: 1_800_000, modified_at: Date.now() - 86_400_000, kind: 'mods', enabled: !mockModDisabled.has('mods/sodium.jar'), version: '0.6.0', author: 'jellysquid3', source: 'modrinth' },
    { name: 'iris.jar', display_name: 'Iris Shaders', path: 'mods/iris.jar', size: 2_700_000, modified_at: Date.now() - 172_800_000, kind: 'mods', enabled: !mockModDisabled.has('mods/iris.jar'), version: '1.8.0', author: 'coderbot', source: 'modrinth' },
    { name: 'fabric-api.jar', display_name: 'Fabric API', path: 'mods/fabric-api.jar', size: 2_100_000, modified_at: Date.now() - 259_200_000, kind: 'mods', enabled: !mockModDisabled.has('mods/fabric-api.jar'), version: '0.110.0', author: 'FabricMC', source: 'modrinth' },
    { name: 'old-tweaks.jar.disabled', display_name: 'Old Tweaks', path: 'mods/old-tweaks.jar.disabled', size: 805_000, modified_at: Date.now() - 604_800_000, kind: 'mods', enabled: !mockModDisabled.has('mods/old-tweaks.jar.disabled'), version: '1.2.1', author: 'PDX' },
  ]
}

async function mockRequest<T>(operation: string, payload: Record<string, unknown>): Promise<T> {
  await new Promise((resolve) => window.setTimeout(resolve, 220))
  if (operation === 'bootstrap') return structuredClone(fallbackState) as T
  if (operation === 'world_search') {
    return {
      structures: [
        { name: 'village', x: 96, y: 64, z: -48 },
        { name: 'mineshaft', x: -160, y: 24, z: 112 },
      ],
      biomes: [
        { name: 'plains', x: 8, y: 72, z: 8 },
        { name: 'forest', x: -120, y: 70, z: 40 },
      ],
      ores: [
        { name: 'iron_ore', x: 40, y: 32, z: 12 },
        { name: 'diamond_ore', x: -64, y: -48, z: 90 },
      ],
      scanned: 512,
      spawn: { x: 0, z: 0 },
    } as T
  }
  if (operation === 'world_markers_get') {
    let markers: unknown = []
    try {
      markers = JSON.parse(localStorage.getItem('nivora-demo-world-markers') ?? '[]')
    } catch {
      markers = []
    }
    return { markers, player: { x: 12, y: 70, z: -4 }, bed: null, world: '' } as T
  }
  if (operation === 'world_markers_set') {
    localStorage.setItem('nivora-demo-world-markers', JSON.stringify(payload.markers ?? []))
    return { saved: true, count: Array.isArray(payload.markers) ? payload.markers.length : 0 } as T
  }
  if (operation === 'theme_list') return { themes: structuredClone(mockThemes) } as T
  if (operation === 'theme_save') {
    const theme = structuredClone(payload.theme) as LauncherThemePreset
    const existing = mockThemes.findIndex((item) => item.id === theme.id)
    if (existing >= 0) mockThemes.splice(existing, 1, theme)
    else mockThemes.push(theme)
    return { theme, themes: structuredClone(mockThemes) } as T
  }
  if (operation === 'theme_preview' || operation === 'theme_import') {
    try {
      const parsed = JSON.parse(String(payload.data || '')) as LauncherThemePreset
      const theme = { ...parsed, id: parsed.id || `imported-${Date.now()}`, name: parsed.name || 'Импортированная тема' }
      if (operation === 'theme_import') {
        const existing = mockThemes.findIndex((item) => item.id === theme.id)
        if (existing >= 0) mockThemes.splice(existing, 1, theme)
        else mockThemes.push(theme)
        return { theme, themes: structuredClone(mockThemes) } as T
      }
      return { theme } as T
    } catch {
      throw new Error('Файл темы повреждён или не JSON')
    }
  }
  if (operation === 'theme_delete') {
    const themeId = String(payload.theme_id || '')
    const index = mockThemes.findIndex((item) => item.id === themeId)
    if (index >= 0) mockThemes.splice(index, 1)
    return { removed: index >= 0, themes: structuredClone(mockThemes) } as T
  }
  if (operation === 'theme_export') {
    const theme = mockThemes.find((item) => item.id === String(payload.theme_id || ''))
    if (!theme) throw new Error('Тема не найдена')
    return { file_name: `${theme.id}.nivora-theme.json`, data: window.btoa(unescape(encodeURIComponent(JSON.stringify(theme, null, 2)))) } as T
  }
  if (operation === 'instance_icon_blocks') return { available: true, blocks: mockIsoBlocks() } as T
  if (operation === 'fs_browse') return mockFsBrowse(payload.path ? String(payload.path) : undefined) as T
  if (operation === 'fs_fonts') {
    return { fonts: ['DejaVu Sans', 'Liberation Sans', 'Liberation Serif', 'Liberation Mono', 'Noto Sans', 'Noto Serif', 'Ubuntu', 'Cantarell', 'Roboto', 'Arial', 'Georgia', 'Times New Roman', 'Courier New'] } as T
  }
  if (operation === 'fs_read_file') {
    const path = String(payload.path || '')
    const data = mockFsData.get(path)
    if (data === undefined) throw new Error(`Встроенный проводник: файл не найден: ${path}`)
    const bytes = new TextEncoder().encode(data)
    const offset = Math.min(Math.max(0, Number(payload.offset || 0)), bytes.length)
    const limit = Math.max(0, Math.min(6 * 1024 * 1024, Number(payload.length || bytes.length)))
    const chunk = bytes.slice(offset, offset + limit)
    return { size: bytes.length, offset, length: chunk.length, eof: offset + chunk.length >= bytes.length, data: encodeBytesBase64(chunk) } as T
  }
  if (operation === 'fs_write_file') {
    const path = String(payload.path || '')
    const data = String(payload.data || '')
    mockFsData.set(path, data)
    return { written: true, path, size: data.length } as T
  }
  if (operation === 'fs_create_file' || operation === 'fs_create_directory') {
    const directory = mockFsPath(String(payload.directory || ''))
    const name = String(payload.name || '')
    if (!mockFsDirs.includes(directory)) throw new Error('Папка недоступна')
    if (!name || name === '.' || name === '..' || name.includes('/') || [...name].some((char) => char.charCodeAt(0) === 0 || char.charCodeAt(0) === 92)) throw new Error('Некорректное имя файла или папки')
    const path = mockFsPath(`${directory}/${name}`)
    if (mockFsExists(path)) throw new Error('Файл или папка с таким именем уже существует')
    if (operation === 'fs_create_directory') mockFsDirs.push(path)
    else mockFsData.set(path, '')
    return { created: true, path } as T
  }
  if (operation === 'fs_rename') {
    const source = mockFsPath(String(payload.path || ''))
    const name = String(payload.new_name || '')
    if (!name || name === '.' || name === '..' || name.includes('/') || [...name].some((char) => char.charCodeAt(0) === 0 || char.charCodeAt(0) === 92)) throw new Error('Некорректное имя файла или папки')
    const parent = source.slice(0, source.lastIndexOf('/')) || '/'
    const target = mockFsPath(`${parent}/${name}`)
    if (!mockFsExists(source)) throw new Error('Файл или папка больше недоступны')
    if (mockFsExists(target)) throw new Error('Файл или папка с таким именем уже существует')
    const directory = mockFsDirs.includes(source)
    if (directory) {
      const dirs = mockFsDirs.map((entry) => entry === source || entry.startsWith(`${source}/`) ? `${target}${entry.slice(source.length)}` : entry)
      mockFsDirs.splice(0, mockFsDirs.length, ...dirs)
      for (const [entry, data] of [...mockFsData]) {
        if (entry === source || entry.startsWith(`${source}/`)) {
          mockFsData.delete(entry)
          mockFsData.set(`${target}${entry.slice(source.length)}`, data)
        }
      }
    } else {
      const data = mockFsData.get(source)!
      mockFsData.delete(source)
      mockFsData.set(target, data)
    }
    return { renamed: true, path: target } as T
  }
  if (operation === 'fs_delete') {
    const path = mockFsPath(String(payload.path || ''))
    if (path === MOCK_FS_ROOT || !mockFsExists(path)) throw new Error('Файл или папка недоступны для удаления')
    const directory = mockFsDirs.includes(path)
    if (directory) {
      for (let index = mockFsDirs.length - 1; index >= 0; index -= 1) {
        if (mockFsDirs[index] === path || mockFsDirs[index].startsWith(`${path}/`)) mockFsDirs.splice(index, 1)
      }
      for (const entry of [...mockFsData.keys()]) if (entry === path || entry.startsWith(`${path}/`)) mockFsData.delete(entry)
    } else mockFsData.delete(path)
    return { deleted: true, directory } as T
  }
  if (operation === 'fs_save_text_file') {
    const path = String(payload.path || '')
    const data = String(payload.data || '')
    const expected = String(payload.expected_data || '')
    const current = mockFsData.get(path)
    if (current === undefined) throw new Error('Файл больше недоступен')
    const currentData = window.btoa(unescape(encodeURIComponent(current)))
    if (currentData !== expected) throw new Error('Файл изменился вне лаунчера. Закройте его и откройте заново, чтобы не затереть чужие изменения.')
    mockFsData.set(path, decodeURIComponent(escape(window.atob(data))))
    return { written: true, path, size: data.length } as T
  }
  if (operation === 'fs_open_file' || operation === 'fs_reveal') return rejectBrowserPreviewOperation('Открытие системного файла или папки')
  if (operation === 'settings_profiles_list') return rejectBrowserPreviewOperation('Получение профилей настроек')
  if (operation === 'create_offline_account') {
    const username = String(payload.username || 'Player').trim().replace(/[^\p{L}\p{N}_-]/gu, '').slice(0, 16)
    if (!username) throw new Error('Имя offline-аккаунта пустое')
    const previous = fallbackState.accounts.find((account) => account.kind === 'offline' && account.username.toLowerCase() === username.toLowerCase())
    const accountId = previous?.account_id || (fallbackState.accounts.length === 0 ? 'offline-debug' : `offline-${username.toLowerCase()}`)
    const account: AccountInfo = {
      account_id: accountId,
      kind: 'offline',
      username,
      alias: previous?.alias || '',
      display_name: username,
      expires_at: 0,
      limit_seconds: previous?.limit_seconds || 0,
      used_seconds: previous?.used_seconds || 0,
      is_default: previous?.is_default ?? fallbackState.accounts.length === 0,
    }
    fallbackState.accounts = [...fallbackState.accounts.filter((value) => value.account_id !== account.account_id), account]
    return { account } as T
  }
  if (operation === 'set_default_account') {
    const accountId = String(payload.account_id || '')
    const account = fallbackState.accounts.find((value) => value.account_id === accountId)
    if (!account) throw new Error(`Аккаунт не найден: ${accountId}`)
    fallbackState.accounts = fallbackState.accounts.map((value) => ({ ...value, is_default: value.account_id === accountId }))
    return { account: fallbackState.accounts.find((value) => value.account_id === accountId), accounts: structuredClone(fallbackState.accounts) } as T
  }
  if (operation === 'plugin_install' || operation === 'plugin_set_enabled' || operation === 'plugin_uninstall') {
    throw new Error('Управление плагинами доступно только в desktop launcher')
  }
  if (operation.startsWith('github_plugin_')) {
    throw new Error('Эта функция доступна только в установленном desktop launcher')
  }
  if (operation === 'plugin_network_dns') return rejectBrowserPreviewOperation('DNS-диагностика сети')
  if (operation === 'plugin_network_ping' || operation === 'plugin_network_port_check') {
    return { host: String(payload.host || ''), port: Number(payload.port || 25565), reachable: false, latency_ms: 0, error: 'Диагностика доступна только в desktop launcher' } as T
  }
  if (['plugin_server_list_get', 'plugin_server_list_save', 'plugin_server_list_add', 'plugin_server_list_remove'].includes(operation)) return rejectBrowserPreviewOperation('Списки серверов плагина')
  if (operation === 'save_settings') {
    const values = JSON.parse(JSON.stringify(payload.values || {})) as Record<string, unknown>
    Object.assign(fallbackState.settings, values)
    return { settings: structuredClone(fallbackState.settings) } as T
  }
  if (operation === 'cloud_status') return { status: { provider: 'webdav', configured: false, endpoint: '', username: '', remote_path: 'nivora-launcher', include_accounts: false, last_sync: 0 } } as T
  if (operation === 'cloud_configure') return rejectBrowserPreviewOperation('Настройка облачной синхронизации')
  if (operation === 'cloud_test' || operation === 'cloud_list' || operation === 'cloud_sync' || operation === 'cloud_restore' || operation === 'cloud_delete') return rejectBrowserPreviewOperation('Облачная синхронизация')
  if (operation === 'cloud_disconnect') return rejectBrowserPreviewOperation('Отключение облачной синхронизации')
  if (operation === 'instance_groups') return { groups: [...fallbackState.settings.instance_groups] } as T
  if (operation === 'external_instances_scan') return rejectBrowserPreviewOperation('Поиск внешних экземпляров')
  if (operation === 'external_instance_import') throw new Error('Импорт экземпляров доступен только в desktop launcher')
  if (operation === 'bedrock_runtime_status') return { status: { available: false, supported: false, version: '', message: 'Minecraft Bedrock доступен только в desktop launcher.' } } as T
  if (operation === 'bedrock_versions') return rejectBrowserPreviewOperation('Получение версий Minecraft Bedrock')
  if (operation === 'bedrock_content_list') return rejectBrowserPreviewOperation('Получение файлов Minecraft Bedrock')
  if (operation.startsWith('bedrock_')) throw new Error('Minecraft Bedrock доступен только в desktop launcher')
  if (operation === 'create_instance_group') {
    const name = String(payload.name || '').trim().slice(0, 40)
    if (!name) throw new Error('Название группы не может быть пустым')
    if (!fallbackState.settings.instance_groups.includes(name)) fallbackState.settings.instance_groups.push(name)
    return { groups: [...fallbackState.settings.instance_groups] } as T
  }
  if (operation === 'delete_instance_group') {
    const name = String(payload.name || '').trim()
    if (fallbackState.instances.some((instance) => instance.group === name)) {
      throw new Error('Нельзя удалить группу, пока в ней есть экземпляры')
    }
    fallbackState.settings.instance_groups = fallbackState.settings.instance_groups.filter((group) => group !== name)
    return { groups: [...fallbackState.settings.instance_groups] } as T
  }
  if (operation === 'update_instance_profile') {
    const name = String(payload.name || '')
    const instance = fallbackState.instances.find((item) => item.name === name)
    if (!instance) throw new Error(`Экземпляр не найден: ${name}`)
    const group = String(payload.group || '').trim()
    if (group && !fallbackState.settings.instance_groups.includes(group)) {
      throw new Error('Сначала создайте выбранную группу')
    }
    instance.display_name = String(payload.display_name || instance.name).trim() || instance.name
    instance.description = String(payload.description || '').trim()
    instance.group = group
    // мок сохраняет все поля профиля
    if (payload.icon_data) {
      const data = String(payload.icon_data)
      instance.icon = data.startsWith('data:') ? data : `data:image/png;base64,${data}`
    } else if (payload.clear_icon) {
      instance.icon = ''
    }
    if (payload.banner_data) {
      const data = String(payload.banner_data)
      instance.banner = data.startsWith('data:') ? data : `data:image/png;base64,${data}`
    } else if (payload.clear_banner) {
      instance.banner = ''
    }
    if (payload.notes !== undefined) instance.notes = String(payload.notes || '')
    if (Array.isArray(payload.tags)) instance.tags = payload.tags.map(String).filter(Boolean).slice(0, 12)
    return { instance, groups: [...fallbackState.settings.instance_groups] } as T
  }
  if (operation === 'instance_details') {
    const name = String(payload.name || '')
    const instance = fallbackState.instances.find((item) => item.name === name)
    if (!instance) throw new Error(`Экземпляр не найден: ${name}`)
    const settings = mockInstanceSettings.get(name) || defaultMockInstanceSettings()
    const mods: InstanceAsset[] = instance.kind === 'server' || instance.game_edition === 'bedrock' ? [] : mockInstanceMods()
    return {
      instance,
      settings: structuredClone(settings),
      assets: { mods, resourcepacks: [], shaders: [] },
      worlds: instance.name === 'vanilla-1-21'
        ? [{ id: 'vanilla-1-21:new-world', name: 'Новый мир', path: 'saves/Новый мир', size: 48_300_000, last_played: Date.now() - 3_600_000, icon: '', datapacks: [] }]
        : [],
      servers: [],
      snapshots: { mods: [], resourcepacks: [], shaders: [], saves: [] },
    } as T
  }
  if (operation === 'mod_profiles_get') {
    return { active: mockModProfiles.active, profiles: mockProfileSummaries() } as T
  }
  if (operation === 'mod_profiles_save') {
    const label = String(payload.profile || '').trim()
    if (!label) throw new Error('Введите название набора')
    const mods = mockInstanceMods().map((mod) => ({
      file: mod.name.replace(/\.disabled$/, ''),
      enabled: !mockModDisabled.has(mod.path),
    }))
    const existing = mockModProfiles.profiles.find((profile) => profile.name === label)
    if (existing) {
      existing.mods = mods
      existing.created = Date.now()
    } else {
      mockModProfiles.profiles.push({ name: label, created: Date.now(), mods })
    }
    return { active: mockModProfiles.active, profiles: mockProfileSummaries() } as T
  }
  if (operation === 'mod_profiles_apply') {
    const label = String(payload.profile || '').trim()
    const profile = mockModProfiles.profiles.find((item) => item.name === label)
    if (!profile) throw new Error(`Набор «${label}» не найден`)
    let changed = 0
    for (const mod of profile.mods) {
      const path = `mods/${mod.file}`
      const wantDisabled = !mod.enabled
      if (mockModDisabled.has(path) !== wantDisabled) {
        changed += 1
        if (wantDisabled) mockModDisabled.add(path)
        else mockModDisabled.delete(path)
      }
    }
    mockModProfiles.active = label
    return { active: label, profiles: mockProfileSummaries(), changed } as T
  }
  if (operation === 'mod_profiles_delete') {
    const label = String(payload.profile || '').trim()
    const index = mockModProfiles.profiles.findIndex((item) => item.name === label)
    if (index === -1) throw new Error(`Набор «${label}» не найден`)
    mockModProfiles.profiles.splice(index, 1)
    if (mockModProfiles.active === label) mockModProfiles.active = ''
    return { active: mockModProfiles.active, profiles: mockProfileSummaries() } as T
  }
  if (operation === 'mod_dependency_graph') {
    return {
      nodes: [
        { id: 'sodium', file: 'sodium.jar', display_name: 'Sodium', version: '0.6.0', enabled: true, source: 'modrinth', loader: 'fabric', dependencies: [{ id: 'fabric-api', constraint: 'любая', optional: false }] },
        { id: 'iris', file: 'iris.jar', display_name: 'Iris Shaders', version: '1.8.0', enabled: true, source: 'modrinth', loader: 'fabric', dependencies: [{ id: 'sodium', constraint: '>=0.6', optional: false }, { id: 'fabric-api', constraint: 'любая', optional: true }] },
        { id: 'fabric-api', file: 'fabric-api.jar', display_name: 'Fabric API', version: '0.110.0', enabled: true, source: 'modrinth', loader: 'fabric', dependencies: [] },
        { id: 'old-tweaks', file: 'old-tweaks.jar.disabled', display_name: 'Old Tweaks', version: '1.2.1', enabled: false, source: '', loader: 'fabric', dependencies: [{ id: 'fabric-api', constraint: 'любая', optional: false }] },
      ],
      edges: [
        { from: 'sodium', to: 'fabric-api', optional: false, constraint: 'любая' },
        { from: 'iris', to: 'sodium', optional: false, constraint: '>=0.6' },
        { from: 'iris', to: 'fabric-api', optional: true, constraint: 'любая' },
        { from: 'old-tweaks', to: 'fabric-api', optional: false, constraint: 'любая' },
      ],
      missing: [{ id: 'architectury', required_by: 'old-tweaks', optional: true }],
    } as T
  }
  if (operation === 'mod_removal_impact') return { mod_id: String(payload.mod_id || ''), breaks: ['Iris Shaders'] } as T
  if (operation === 'save_instance_settings') {
    const name = String(payload.name || '')
    const current = mockInstanceSettings.get(name) || defaultMockInstanceSettings()
    const values = (payload.values || {}) as Partial<InstanceSettings>
    const settings: InstanceSettings = {
      ...current,
      ...values,
      console_colors: {
        ...current.console_colors,
        ...values.console_colors,
      },
    }
    mockInstanceSettings.set(name, settings)
    return { settings: structuredClone(settings) } as T
  }
  if (operation === 'versions') {
    return {
      versions: ['1.21.4', '1.21.1', '24w14a', '1.20.1', 'b1.8.1', 'a1.2.6', '1.16.5'].map((id) => ({
        id,
        type: id.startsWith('a') ? 'old_alpha' : id.startsWith('b') ? 'old_beta' : id.includes('w') ? 'snapshot' : 'release',
        release_time: '',
      })),
    } as T
  }
  if (operation === 'java_options') return rejectBrowserPreviewOperation('Получение списка Java')
  if (operation === 'java_autoinstall') return rejectBrowserPreviewOperation('Загрузка Java')
  if (operation === 'instance_world_preview') {
    const mode = payload.mode === 'iso' ? 'iso' : 'map'
    return {
      png_base64: mode === 'iso' ? 'iVBORw0KGgoAAAANSUhEUgAAAHgAAABaCAYAAABzAJLvAAABkklEQVR4nO3XvVHDQBCA0TM1QOIKqMRFOHJMQDEEjokowpVQgRPowUQ3YzQyyLaku1u9F3msZHe+0c+lBAAAAAAAAAAAAAAAAAAAtGJVeoA5HY9fp/x7vX5axO6LWPI8bFf00A+lB2Ba4QP/dfcOud668IGXTuDgmgu8229Pu/128GP1v4+o6B9ZzSx3Ker7y8e/Oyz5K7r65YberZdCb143p5RSOrwdVn3n4PPr909bn2qXuuYxfC6HvjZc1NDVLXNr2Oz4+Z1Suj1UtNDVLDFW2PXz46//h7yj+0QJXXz4qcJ2LTV0saHnCtu1tNCzD1sqbNctoVuM3OQdPFbklIaFbjFsVnTgWu7mlPpDtxw2q2Lw2kJHCJtVtUDp0PeeoWtU5SJzhx77DF2TqheYOvTUZ+gaNDH42KHnPkOX1MzA90ZO6f53tMAzGCP0tVoMmzU7+ByhWw6bNb/AFKEjhM3CLDJG6Ehhs3AL3RI6Ytgs7GJDQkcOm4VfsC/0EsIuTonjFQAAAAAAAAAAAAAAAAT2A5LE3hFJxeTQAAAAAElFTkSuQmCC' : 'iVBORw0KGgoAAAANSUhEUgAAAIAAAABgCAYAAADVenpJAAANTklEQVR4nO1dXWgc1xU+lmdnZ1YhaxNCW9OHgpFseaWNKmzLkILz0BdBMKV+KGrAgThgnIqEpMEEQ4IpoQE/+KHgPJQqxaQYUqUxSMEmxbHd0jwEQ+yAa1RZUoRs/VnYIehZch/kM/7mzB1Je+fOzF3tHjD+ud7R7HznnvOdn3tmy49/1vmImtKw0pL3DTQlX2kqQINLUwEaXJoK0ODSVIAGl6YCNLg0FaDBpakADS5NBWhwcfK+gbRke+9r1OJ41FLwgt+3Fjxauncz9G+1rP3wzUd5fy3jsmWzpIJ/0nc6McC1rs1dOpH3104sdWsBnnn+rdQBXm+t3PNK6N8Wr/0x78dSs9SVBZAPPE/wN4u7qAsF+OmhP1kH8EbXbLcKVitAHn49rbV7w6/n/TiVYqUC/OiXf7ASRBNrD746k/fjDYlVCvDsCyetAapRIghrEkGNBD5HEDZI7hbAhnAu77U8iWKuCpAF+B+/dJtOfn6Z+ne204X701QoOuS4DjlFh96sdNP1GxPkeQXyPZeGFqZCa/y59691b1qXkJsCpAX+mV+N0/m5SXKKDhWKDvUu+QHAvucGawz+yOJdcooOHW3fQ+fnJmmgo0q+70bW+PODM2N0dbiailXII3eQuQKkkaM/1TcVAnigo0qDM2MB+BfuT4cAHpwZo9nR+YhVYPB558dZBf770fY9dOKLvXXtEjJVANPg/65tKNilCCKCvx6IhaJDx3Z1rioQgM9Kw4rFa47r0JG23RFrcvhMS126hMyiAJPg9/b+nXaUTtPI4l060rY75Nd5d/PO9z2Xju3qjPh1/Ny52fHIzi8UHfI9N1i7fmOC+ne2k/P4333PpYGOKhWKDl2/MUGVziv0wYuTdRclZGIBTIH/l9+MRvwz7mA07SqfL8037m4mgyqiKD8nuQJyDP51fORAXSSOMqkGJgW/p2c4ZNpV5Mz3XZodnSfHdZR+nXcwr6lMu+qaaPaHFla5Blsavhd0CXyfO0r/JqfTof9N/DrRd09bUrcASdn+2cNjyl3KQJ2bHQ+ZdvT5SOpUvrtQdAKl4TUJvip8lNEFcgy+Jt7LrdHfWssHUuUAJsE/+fllGlm8S77nRsDH3e17rhJ8p+jQ0MJUJETENb7m4MxY8DkG/9iuzsDnM8dgZUF3gdEF84+9+z6zlg+kpgBJwe/pGQ78OoLIO5iJmvTd0j/z7laBKEmk77n0ZqU7UAxJFNnss2KwQiEZlCSS/7yjdDoRH3jm+bdSwSk1BTDh89GvH2nbHRAwp+gEa2gVGGDe+Z5XCHa3JIro16XFYI6Ba2j2kXxi5MH3wlaBlYatQlf1n9bxgVQ4QJLCjjT7KvatImCS0cv8QJx/jssBMMDnZseVn1NFCaxQ8pqSYL5xcb81fMC4AiQBH9m+apfKFC6Cj3xAtaZKC2N6l38eAiUJZlwtQRWSyhBRKkaSxJHJlLHxMNCU2ecHLh8cPnDJ6DHJI8337Og8eY+vubKysgriYyDnxxbIcR1aefRoXfDRlfDaehlF5BF8zVN9+kUmk2JUAXQ7eVbNfjWSyIlL1qBLCFX1IAGEfn3q5l1yXIc+mZ4gx92qBN8pOuS4W+mvk6PB39/+9BKVnvYjkQeGj0zyUDGYKMo1zEf4nkvdP7+oFSI++8JJY/UCoyRQN9bldGvvkh8KoVR+ncGQGT5Z8RvoqNLZO7fo7U8vhQBeC/w4q/C3qbFQ5MFKym6GuQISU8kH2GKMLN4NhYi6z8yUGOMAug2ce/d9FjG1svwax9pVqV/fc+nP47c3DHCtaw+nH0Z+njT7Mg2NSiOTWIWio11eNtFoaswF6Ob2B2ecIF6Xu1s+OBmy9S75gdkfWpii5eWVxABvZO2T6Qk6Xn0uQjD5O/DOl4QWcxX4/U71Pa3FB0yIMQXQCWnYZHpgTjnXjn52LavA/zcr8JEr/L5n75OkEqSTkfCxksrQEnnLhfvT1FI4kAsZNOICdE7sfPzS7dh2LLnzVTE5hmxI3LIAX7oE2Vugyh3IyqSqrqGTH0hKBo1YAB3/pWrKCMXritBLpRh5go9rcbtbugRZnELLlgcZNKMAGsmM/r7wzuA8/FoVP0mkzs9N0pblFSvAx1qCVG5ek61osoS8dM+reTMlxs4A/jWDX+m8EnkAqnLv+blJZUKGFWPZAvAdd2twH4MzY5ECFP8/WUhS9Sie6puqeTMlxi7pBXRSv7wzEHyMkWUkILNqSBbzBp/X2EJhIYmLRVhCRrOPhaT+gAzWtpm2976WrwLopH65cid3jSrDh0QKU6pn79yyBnzOGuLOl5yGdz6XkFWc5mj7Hq3nma8C1HizLQUv4tdli9dARzXS5YPp3YJFO1+uYRgoS8hH2/c8+X+ihY2/u87zzFUBdJgrNnNghy77fFlMwRAKfalt4KNpZ+XmMJddl1RudId5RAKJowCdBFDQug27W4ZQvDNUmTPv8YOzCXzH3Rp8F/kdeOfLJJYqwZV1JJBYAXRyAJjCxV9M+OSOUjV+2gY+mn2ZpYycVoL8ABLh2dF5ainszzQSMEYCayEv2DrFpg+rgewScEexYoSyhhaBj5EAm3b0+XhgBa0eEuH+ne1azzOJJE4F64SBH7w4GenWUVXLsL4uU8a25ABw7eByOfZwSdwBEix1H2nbTe9+2VPz8/z+6w+18cslDJTZP+kTmQzGgT/QUbUO/PmxheA+MczFtjGV1cMmF99zMw8DjXAAnTCQQyHMnOHJGw6h4o6A2QY+klZWUnkWERNYqhPK5+cmqaXwi0zDwMQKoNsBJHPmHD8ji5bHrrDEerBS2VCLV1Zrr3Z1xbafq04WqazeQEeVjo9nGwYmdgH3hl+vORLgHAA+EI6RmRBh4yfG1mhObQFfKjDubswMIviS7D4pCNUG/sLl9xLhl0s18OpwlQ72TYVCPfaJqgYRjASw67e1XLKCDLaW/dCBFRnmomVTHTlL0hqWVIz3A2zUJTBZkmwfQz2ZT1c1iGxZXsmdD+B9qkbLyNYwVY7j+o0J+pdGTiWpGLUAtUYCsqeOq2WyrUo1ywfX/uE+yA381nJJeZ8ygymtgqo7KOscAJHBrmCdeb7YEYx8QPbYx50Cws/FHfZIG/y4kTTSemGrOEcJGAbqNIWaOCFk7FyATk0Aj3arwMcaurQYMmXcWi5lDj76fNnvzz4fq4HY94gHWLkKWKslNSHGFECnJnD4TEskc4aHRJgPyHoB8wF0CQMdVXpqe4kOLpdTJ3y889F8S/fE0UxccgjrGjrZv6ThX4CbkasQ0fdff6ilxe9f6w5y5pg84Z2PDRQBw4YSqyymeF6BSmWfWsu+UfBf7eqi1rIfyt+v1cUkj4tjEwjWNXTBNzU7yOzRMI0vgplBLIqopn1gDgBbruIOY7ZuK9FT20uJwH+5UqFS2Y+YdjythLE8xvmcH8BeBrmm+8yMYWbsSkS0cPk9rczgGxf3B/4SdxSmjFUDH1QjYrACx9d8uVIJdvB6XKF1W4ne2befHk4/DA6GYrMKTiyREYt0Xfgd0HXxmu6QSZODJI1PCNEhg8gH0JeqTCZyBV6TLgH9rOrgCQMsFaN1WynUqSSJmxwfw+YdXZcqfY1NoWzZkkwYNSmpTAhJMh+IZ/2qxr2q5vfJcwJrjZNThY9y7p/c3TJZI9vWQ3G+uM+4dvck4CdN/UpJZUbQg6/OaPu2E1/sDflLdgmYT8eWKzankgzyTlRl3DDnIMHHyp0cRsX8Q/b34e5GQouuy0bwiVJSACK9MjH//u1/X4mQLDwehqaWS8hxIMp2M3QzKhLJ7gJTuKpEzlrjZbGohUqadLB0KjilclUimrt0QpsPLN27SXe+OxR64FgswgqcamQLgoiDG7gIo+IYcrZfXCaSz/gh+cQWL/x52OiRFPy0hkVaPym0p2c4UkbdyIsfIodNFRNE1psiKnlE3ITRuD4A/pyt4BNlNCw66VvA+Cj5emCoysvYWKI6gi5BVBFFJHUql6AaYsUKZTP4RCm6gNAPSfAAOEQ8/Z+uAAxJwNjnI+FDAoZAscWQCRmsPqqKUzLvjyEig48c490ve4y8TCJtyeyFESZf+7o6WiY6JURVgVOFeqrZfhJ8SSJlxU+u8b0knQ6Oa1m8bDKzF0b88M1HRsBvKXh0fOQAXR2uBkBx6CXPG6partBE49l9JIO8u5koypCUCSYS0zvfHao78IlyeGdQGm8FZaIYN2ACTbRq6GPcbII4joHWxPSrYrIEnyjHt4al9SbwSueVyAscVG8BkynjuHlEMsN3bFdnolm/eRI+lTTEewNVkcB6KWPkESZNu03gE1nw5tDN/KJo28EnskABWNJyCTavpZHbr1WseXm0ySihHtZsAJ/IIguAojt3uB7W8nxRtEqsVACWNF4zm9da2u//0xWrFYClnolikrP7WUhdKABLPRHFPN4EriN1pQAoNlqFPMM5XalbBZCSRVKpXvx6LbJpFEBKGu4iyxx9VrJpFaApGxNrEkFNyUeaCtDg0lSABpemAjS4NBWgwaWpAA0uTQVocGkqQIPL/wFqLcqhgewahgAAAABJRU5ErkJggg==',
      png_path: mode === 'iso' ? '/demo-world-iso.png' : '/demo-world-map.png',
      width: 916,
      height: 700,
      mode,
      world: String(payload.world || 'Новый мир'),
      world_folder: 'saves/Новый мир',
      columns: 96,
      spawn: { x: 12, z: -8 },
    } as T
  }
  if (operation === 'instance_advancements') return rejectBrowserPreviewOperation('Чтение достижений')
  if (operation === 'instance_prewarm') return rejectBrowserPreviewOperation('Прогрев экземпляра')
  if (operation === 'security_status') {
    return {
      platform: 'linux',
      sandbox: 'none',
      bubblewrap: false,
      bubblewrap_path: '',
      strict_available: false,
      profiles: ['compat', 'off', 'manual', 'strict'],
      permissions: ['network:game', 'files:instance', 'files:host-read', 'files:host-write', 'process:spawn', 'chat:read', 'input:capture', 'native:load'],
    } as T
  }
  if (operation === 'java_validate') return rejectBrowserPreviewOperation('Проверка Java')
  if (operation === 'loader_choices') {
    return {
      choices: [
        { loader: payload.loader as LoaderId, version: 'latest', installer_url: '' },
      ],
    } as T
  }
  if (operation === 'install') return rejectBrowserPreviewOperation('Установка экземпляра')
  if (operation === 'instance_repair_version') return rejectBrowserPreviewOperation('Проверка версии экземпляра')
  if (operation === 'instance_upgrade_plan') return mockInstanceUpgradePlan(payload) as T
  if (operation === 'instance_upgrade_apply') return mockInstanceUpgradeApply(payload) as T
  if (operation === 'auto_repair_diagnose') return rejectBrowserPreviewOperation('Диагностика экземпляра')
  if (operation === 'auto_repair_apply') throw new Error('Авто-починка доступна только в desktop launcher')
  if (operation === 'auto_repair_mute') {
    const kinds = Array.isArray(payload.kinds) ? payload.kinds.map(String) : []
    const current = fallbackSettings.auto_repair_muted
    fallbackSettings.auto_repair_muted = payload.muted === false ? current.filter((kind) => !kinds.includes(kind)) : [...new Set([...current, ...kinds])]
    return { settings: structuredClone(fallbackSettings) } as T
  }
  if (operation === 'skins_list') return rejectBrowserPreviewOperation('Получение списка скинов')
  if (operation === 'check_remote_release') return rejectBrowserPreviewOperation('Проверка обновлений лаунчера')
  if (operation === 'skins_export') return rejectBrowserPreviewOperation('Экспорт скина')
  if (operation === 'instance_log') return rejectBrowserPreviewOperation('Чтение журнала экземпляра')
  if (operation === 'instance_versions') return rejectBrowserPreviewOperation('Получение версий экземпляра')
  if (operation === 'shader_analyze' || operation === 'shader_benchmark_status') return rejectBrowserPreviewOperation('Диагностика шейдеров')
  if (['instance_file_list', 'instance_file_read', 'instance_file_write', 'instance_file_mkdir', 'instance_file_upload', 'instance_file_delete', 'instance_log_archives', 'instance_log_archive_read'].includes(operation)) return rejectBrowserPreviewOperation('Операции с файлами экземпляра')
  if (operation === 'microsoft_login_status') return { status: 'idle' } as T
  if (operation === 'mods_search') {
    const query = String(payload.query || '')
    const projectType = String(payload.project_type || 'mod')
    const page = Number(payload.page || 0)
    const limit = Number(payload.limit || 20)
    if (projectType === 'modpack') {
      const catalogId = String(payload.catalog_id || '')
      const catalog = fallbackState.settings.resource_catalogs.find((item) => item.id === catalogId)
      if (!catalog) throw new Error('Выберите каталог модпаков в настройках')
      const catalogResults = catalog.kind === 'modrinth'
        ? MOCK_MODRINTH_HITS.filter((item) => item.project_type === 'modpack').map((item) => ({ ...item, source: catalog.kind, catalog_id: catalog.id }))
        : demoModpacksForCatalog(catalog)
      if (!catalogResults) throw new Error(`Предпросмотр не поддерживает каталог модпаков «${catalog.name}»`)
      return searchDemoModpacks(catalogResults, query, page, limit) as T
    }
    const category = String(payload.category || '')
    const hits = MOCK_MODRINTH_HITS.filter((item) => item.project_type === projectType && (!category || item.categories?.includes(category)))
    const needle = query.trim().toLowerCase()
    const results = needle ? hits.filter((item) => `${item.title} ${item.description}`.toLowerCase().includes(needle)) : hits
    return { results, page, page_size: results.length, total: results.length, has_more: false } as T
  }
  if (operation === 'modpack_import') throw new Error('Импорт модпака доступен только в desktop launcher')
  if (operation === 'server_cores') return { cores: fallbackState.server_cores || [] } as T
  if (operation === 'server_core_versions') return rejectBrowserPreviewOperation('Получение версий серверного ядра')
  if (operation === 'server_plugin_catalogs') return { catalogs: fallbackState.settings.plugin_catalogs, active_catalog_id: fallbackState.settings.active_plugin_catalog_id } as T
  if (operation === 'save_server_plugin_catalogs') return rejectBrowserPreviewOperation('Сохранение каталогов плагинов сервера')
  if (operation === 'server_create') return rejectBrowserPreviewOperation('Создание сервера')
  if (operation === 'server_save_config') return rejectBrowserPreviewOperation('Сохранение настроек сервера')
  if (operation.startsWith('server_network_')) throw new Error('Открытие сервера в интернет доступно только в desktop launcher')
  if (['server_start', 'server_stop', 'server_restart', 'server_command'].includes(operation)) throw new Error('Запуск и управление процессом сервера доступны только в desktop launcher; браузерный preview не запускает Java')
  if (['server_status', 'server_log', 'server_details'].includes(operation)) return rejectBrowserPreviewOperation('Получение состояния сервера')
  if (['server_file_list', 'server_file_read', 'server_file_write', 'server_file_mkdir', 'server_file_upload', 'server_file_delete'].includes(operation)) return rejectBrowserPreviewOperation('Операции с файлами сервера')
  if (operation === 'server_core_download') return rejectBrowserPreviewOperation('Загрузка ядра сервера')
  if (['server_snapshot_list', 'server_snapshot_create', 'server_snapshot_restore', 'server_snapshot_delete'].includes(operation)) return rejectBrowserPreviewOperation('Операции со снапшотами сервера')
  if (['server_plugin_search', 'server_plugin_details', 'server_plugin_updates', 'server_plugin_update'].includes(operation)) return rejectBrowserPreviewOperation('Каталог и обновление плагинов сервера')
  if (operation === 'mods_details') {
    const catalogId = String(payload.catalog_id || '')
    const catalog = fallbackState.settings.resource_catalogs.find((item) => item.id === catalogId)
    const projectType = String(payload.project_type || 'mod')
    const catalogResults = projectType === 'modpack' && catalog
      ? catalog.kind === 'modrinth'
        ? MOCK_MODRINTH_HITS.filter((item) => item.project_type === 'modpack').map((item) => ({ ...item, source: catalog.kind, catalog_id: catalog.id }))
        : demoModpacksForCatalog(catalog) || []
      : MOCK_MODRINTH_HITS
    const hit = catalogResults.find((item) => (item.project_id || item.id) === String(payload.project_id || payload.id || ''))
    return { details: hit ? { ...hit, license: { id: 'mit', name: 'MIT License' } } : {}, compatible_versions: [], catalog_id: catalogId } as T
  }
  if (operation === 'instance_shortcut_status') return { supported: false, platform: 'web', desktop: { exists: false, path: '' }, menu: { exists: false, path: '' } } as T
  if (operation === 'instance_shortcut_create' || operation === 'instance_shortcut_remove') throw new Error('Ярлыки доступны только в desktop launcher')
  if (operation === 'shortcut_take_launch_request') return { name: null } as T
  if (operation === 'shortcut_take_join_request') return { join: null } as T
  if (operation === 'instance_mod_list_export') return rejectBrowserPreviewOperation('Экспорт списка модов')
  if (operation === 'mods_check_updates') return rejectBrowserPreviewOperation('Проверка обновлений модов')
  if (operation === 'mods_update') return rejectBrowserPreviewOperation('Обновление мода')
  if (operation === 'instance_compare') throw new Error('Сравнение экземпляров доступно только в desktop launcher: браузерный preview не читает каталоги сборок')
  if (operation === 'instance_port_changes') throw new Error('Перенос правок доступен только в desktop launcher')
  if (operation === 'instance_autotune') throw new Error('Автонастройка доступна только в desktop launcher')
  if (operation.startsWith('benchmark_')) throw new Error('Бенчмарк доступен только в desktop launcher')
  if (operation === 'plugin_dev_init' || operation === 'plugin_dev_lint' || operation === 'plugin_dev_pack' || operation === 'plugin_dev_verify' || operation === 'plugin_dev_keypair') {
    throw new Error('Инструменты автора плагинов доступны только в desktop launcher')
  }
  if (['world_backup_list', 'world_backup_create', 'world_backup_restore', 'world_backup_delete', 'world_backup_schedule_get', 'world_backup_schedule_set'].includes(operation)) return rejectBrowserPreviewOperation('Операции с резервными копиями миров')
  if (operation === 'instance_pins_get' || operation === 'instance_pin_toggle') return rejectBrowserPreviewOperation('Закрепление ресурсов')
  if (operation === 'mods_update_all_safe') throw new Error('Безопасное обновление доступно только в desktop launcher')
  if (operation === 'mods_update_rollback') throw new Error('Откат обновлений доступен только в desktop launcher')
  if (operation === 'mods_update_sessions') return rejectBrowserPreviewOperation('История обновлений модов')
  throw new Error(`Операция ${operation} недоступна в браузерном предпросмотре`)
}

export const bridge = {
  pluginDevChanges: () => request<{ enabled: boolean; generation: string; requests: Record<string, number> }>('plugin_dev_changes'),
  pluginDevInit: (directory: string) => request<{ directory: string }>('plugin_dev_init', { directory }),
  pluginDevLint: (directory: string) => request<{ warnings: string[] }>('plugin_dev_lint', { directory }),
  pluginDevPack: (directory: string, output: string, key?: string) => request<{ archive: string }>('plugin_dev_pack', { directory, output, key }),
  pluginDevVerify: (archive: string) => request<PluginVerifyResult>('plugin_dev_verify', { archive }),
  pluginDevKeypair: (privatePem: string, publicPem: string) => request<PluginKeypairResult>('plugin_dev_keypair', { private_pem: privatePem, public_pem: publicPem }),
  pluginOperationTrace: (pluginId: string, method: string, args: Record<string, unknown>, signal?: AbortSignal, outcome: 'begin' | 'ok' | 'denied' = 'begin', elapsedMs = 0) => request('plugin_api_operation_trace', { plugin_id: pluginId, method, outcome, elapsed_ms: elapsedMs, event: typeof args.event === 'string' ? args.event : '', listener_id: typeof args.listener_id === 'string' ? args.listener_id : '', arguments: Object.fromEntries(Object.keys(args).slice(0, 64).map((key) => [key, '[redacted]'])) }, signal),
  newOperationId: operationId,
  cancelOperation: async (id: string): Promise<void> => {
    if (inTauri()) await invoke('cancel_operation', { operationId: id })
  },
  cancelActiveOperations: async (): Promise<void> => {
    if (!inTauri()) return
    await Promise.all([...activeOperationIds].map((operation_id) => invoke('cancel_operation', { operationId: operation_id })))
  },
  subscribeEvents: async (onEvent: (event: BackendEvent) => void): Promise<UnlistenFn | undefined> => {
    if (!inTauri()) return undefined
    return listen<BackendEvent>('backend-event', (event) => onEvent(event.payload))
  },
  bootstrap: () => request<AppState>('bootstrap'),
  versions: (includeSnapshots = true) =>
    request<{ versions: VersionInfo[] }>('versions', { include_snapshots: includeSnapshots }),
  javaOptions: () => request<{ options: { value: string; label: string; meta?: string }[] }>('java_options'),
  javaValidate: (path: string) => request<{ path: string; version: number }>('java_validate', { path }),
  javaAutoinstall: (feature: number) => request<{ path: string; version: number; label: string; already_installed?: boolean }>('java_autoinstall', { feature }),
  worldPreview: (instance: string, world?: string, mode?: 'map' | 'iso') =>
    request<{ png_path: string; png_base64?: string; width: number; height: number; mode: string; world: string; world_folder: string; columns: number; spawn: { x: number; z: number }; deaths?: { x: number; y: number; z: number; ts?: string; cause?: string }[] | null; map_origin?: { x: number; z: number } | null; spawn_px?: { x: number; y: number } | null }>('instance_world_preview', { instance, world, mode }),
  worldSearch: (
    instance: string,
    world: string,
    kinds?: string[],
  ) =>
    request<{
      structures: { name: string; x: number; y: number; z: number }[]
      biomes: { name: string; x: number; y: number; z: number }[]
      ores: { name: string; x: number; y: number; z: number }[]
      scanned: number
      spawn: { x: number; z: number }
    }>('world_search', { instance, world, kinds }),
  worldMarkersGet: (instance: string, world: string) =>
    request<{
      markers: { name: string; x: number; y: number; z: number }[]
      player: { x: number; y: number; z: number } | null
      bed: { x: number; y: number; z: number } | null
      world: string
    }>('world_markers_get', { instance, world }),
  worldMarkersSet: (
    instance: string,
    world: string,
    markers: { name: string; x: number; y: number; z: number }[],
  ) => request<{ saved: boolean; count: number }>('world_markers_set', { instance, world, markers }),
  instanceAdvancements: (instance: string) => request<{ world: string; done: number; total: number; percent: number; mods_done: number; mods_total: number; mods_percent: number; by_namespace: Record<string, number>; by_namespace_total: Record<string, number>; categories: Record<string, number>; recent: { id: string; gained: number }[] }>('instance_advancements', { instance }),
  instancePrewarm: (instance: string) => request<{ version: string; client_jar_ready: boolean; total_libraries: number; missing_libraries: number; assets_total?: number; assets_missing?: number; warmed_bytes: number }>('instance_prewarm', { instance }),
  securityStatus: () => request<SecurityStatus>('security_status'),
  loaderChoices: (loader: LoaderId, minecraftVersion: string) =>
    request<{ choices: LoaderChoice[] }>('loader_choices', {
      loader,
      minecraft_version: minecraftVersion,
    }),
  saveSettings: (values: Partial<SettingsInfo> & Record<string, unknown>) =>
    request<{ settings: SettingsInfo }>('save_settings', { values }),
  cloudStatus: () => request<{ status: CloudStatus }>('cloud_status'),
  cloudConfigure: (values: { url: string; username: string; remote_path: string; include_accounts: boolean; password?: string }) =>
    request<{ status: CloudStatus; settings: SettingsInfo }>('cloud_configure', values),
  cloudTest: () => request<{ status: CloudStatus; files: CloudFile[] }>('cloud_test'),
  cloudList: () => request<{ status: CloudStatus; files: CloudFile[] }>('cloud_list'),
  cloudSync: () => request<{ result: { uploaded: number; bytes: number }; status: CloudStatus; files: CloudFile[] }>('cloud_sync'),
  cloudRestorePreview: () => request<{ result: { preview: true; manifest_id: string; changes: { key: string; action: string; size?: number; keys?: string[] }[]; skipped: number; files: number; bytes: number; settings: Record<string, unknown> }; status: CloudStatus }>('cloud_restore'),
  cloudRestore: (manifest_id: string) => request<{ result: { restored: number; bytes: number; skipped: number; manifest_id: string }; status: CloudStatus }>('cloud_restore', { confirmed: true, manifest_id }),
  cloudDelete: (key: string) => request<{ status: CloudStatus; files: CloudFile[] }>('cloud_delete', { key }),
  cloudDisconnect: () => request<{ status: CloudStatus; settings: SettingsInfo }>('cloud_disconnect'),
  createOfflineAccount: (username: string) =>
    request<{ account: AccountInfo }>('create_offline_account', { username }),
  loginMicrosoft: () => request<{ account: AccountInfo; messages: string[] }>('login_microsoft'),
  fsBrowse: (path?: string, options: { showHidden?: boolean } = {}) =>
    request<FileBrowserListing>('fs_browse', { path, show_hidden: options.showHidden || undefined }),
  fsFonts: () => request<{ fonts: string[] }>('fs_fonts'),
  fsReadFile: (path: string, offset = 0, length?: number) =>
    request<{ size: number; offset: number; length: number; eof: boolean; data: string }>('fs_read_file', { path, offset, length }),
  fsWriteFile: (path: string, data: string) =>
    request<{ written: boolean; path: string; size: number }>('fs_write_file', { path, data }),
  fsCreateFile: (directory: string, name: string) =>
    request<{ created: boolean; path: string }>('fs_create_file', { directory, name }),
  fsCreateDirectory: (directory: string, name: string) =>
    request<{ created: boolean; path: string }>('fs_create_directory', { directory, name }),
  fsRename: (path: string, new_name: string) =>
    request<{ renamed: boolean; path: string }>('fs_rename', { path, new_name }),
  fsDelete: (path: string) =>
    request<{ deleted: boolean; directory: boolean }>('fs_delete', { path }),
  fsSaveTextFile: (path: string, expected_data: string, data: string) =>
    request<{ written: boolean; path: string; size: number }>('fs_save_text_file', { path, expected_data, data }),
  fsOpenFile: (path: string) =>
    request<{ opened: boolean; path: string }>('fs_open_file', { path }),
  fsReveal: (path?: string) =>
    request<{ opened: boolean; path: string }>('fs_reveal', { path: path || undefined }),
  loginEly: (username: string, password: string) =>
    request<{ account: AccountInfo; messages: string[] }>('login_ely', { username, password }),
  globalSearch: (query: string, signal?: AbortSignal) =>
    request<{
      query: string
      total: number
      results: {
        mods: Array<{ instance: string; instance_kind: string; minecraft_version: string; name: string; path: string; enabled: boolean; size_bytes: number; kind: string }>
        worlds: Array<{ instance: string; instance_kind: string; minecraft_version: string; name: string; path: string; kind: string }>
        resourcepacks: Array<{ instance: string; instance_kind: string; minecraft_version: string; name: string; path: string; kind: string }>
        shaderpacks: Array<{ instance: string; instance_kind: string; minecraft_version: string; name: string; path: string; kind: string }>
      }
    }>('global_search', { query }, signal),
  microsoftLoginStatus: () => request<{ status: string; code?: string; verification_uri?: string }>('microsoft_login_status'),
  deleteAccount: (accountId: string) => request<{ removed: boolean }>('delete_account', { account_id: accountId }),
  setDefaultAccount: (accountId: string) => request<{ account: AccountInfo; accounts: AccountInfo[] }>('set_default_account', { account_id: accountId }),
  moveAccount: (accountId: string, direction: 'up' | 'down') => request<{ accounts: AccountInfo[] }>('move_account', { account_id: accountId, direction }),
  deleteInstance: (name: string) => request<{ instances: InstanceInfo[] }>('delete_instance', { name }),
  instanceShortcutStatus: (name: string) =>
    request<{
      supported: boolean
      platform: string
      desktop: { exists: boolean; path: string }
      menu: { exists: boolean; path: string }
    }>('instance_shortcut_status', { name }),
  instanceShortcutCreate: (name: string, location: 'desktop' | 'menu') =>
    request<{ path: string; location: string; icon: string }>('instance_shortcut_create', { name, location }),
  instanceShortcutRemove: (name: string, location?: 'desktop' | 'menu') =>
    request<{ removed: string[] }>('instance_shortcut_remove', { name, location }),
  shortcutTakeLaunchRequest: () => request<{ name: string | null }>('shortcut_take_launch_request'),
  shortcutTakeJoinRequest: () => request<{ join: PlicateJoinTarget | null }>('shortcut_take_join_request'),
  instanceModListExport: (name: string, format: 'markdown' | 'csv' | 'text' = 'markdown', includeDisabled = true, save = false) =>
    request<{ content: string; format: string; count: number; file_name: string; path?: string; dir?: string }>('instance_mod_list_export', { name, format, include_disabled: includeDisabled, save: save || undefined }),
  duplicateInstance: (source: string, target: string) =>
    request<{ instance: InstanceInfo }>('duplicate_instance', { source, target }),
  externalInstances: () => request<{ candidates: ExternalInstanceCandidate[] }>('external_instances_scan'),

  importExternalInstance: (sourcePath: string, targetName?: string) =>
    request<{ instance: InstanceInfo; instances: InstanceInfo[] }>('external_instance_import', { source_path: sourcePath, target_name: targetName }),

  jvmPresetsList: () =>
    request<{ presets: import('../types').JvmPreset[] }>('jvm_presets_list'),
  optimizationAnalyze: (name?: string) =>
    request<{ report: import('../types').OptimizationReport }>('optimization_analyze', name ? { name } : {}),
  optimizationApply: (opts: {
    name?: string
    preset_id: string
    memory_mib?: number
    graphics_mode?: string
  }) => request<{ ok: boolean; preset_id: string }>('optimization_apply', opts),
  launchHistory: (name: string) =>
    request<{ history: import('../types').LaunchHistoryEntry[] }>('launch_history', { name }),
  cacheStats: () => request<{ cache: import('../types').CacheStats }>('cache_stats'),
  cachePrune: (maxAgeHours?: number) =>
    request<{ deleted_files: number }>('cache_prune', { max_age_hours: maxAgeHours ?? 48 }),
  instanceDetails: (name: string) => request<InstanceDetails>('instance_details', { name }),
  bedrockRuntimeStatus: (name = '') => request<{ status: BedrockRuntimeStatus }>('bedrock_runtime_status', { name }),
  bedrockVersions: (name: string, refresh = false) =>
    request<BedrockVersionsResult>('bedrock_versions', { name, refresh }),
  bedrockSetupVersion: (name: string, edition: 'release' | 'preview', version: string) =>
    request<{ started: boolean; already_running?: boolean }>('bedrock_setup_version', { name, edition, version }),
  bedrockSetupStatus: (name: string) =>
    request<BedrockSetupStatus>('bedrock_setup_status', { name }),
  bedrockSetupCancel: (name: string) =>
    request<{ stopped: boolean }>('bedrock_setup_cancel', { name }),
  createBedrockInstance: (name: string, displayName = '') =>
    request<{ instance: InstanceInfo; instances: InstanceInfo[] }>('bedrock_create_instance', { name, display_name: displayName }),
  bedrockContentList: (name: string) => request<{ items: BedrockContentItem[] }>('bedrock_content_list', { name }),
  bedrockContentImport: (name: string, fileName: string, data: string) =>
    request<{ items: BedrockContentItem[]; logs: string[] }>('bedrock_content_import', { name, file_name: fileName, data }),
  bedrockContentRemove: (name: string, scope: string, directory: string, itemName: string) =>
    request<{ items: BedrockContentItem[] }>('bedrock_content_remove', { name, scope, directory, item_name: itemName }),
  bedrockStoreLogin: (name: string) => request<{ started: boolean; already_running?: boolean }>('bedrock_store_login', { name }),
  bedrockStoreLoginStatus: (name: string) => request<BedrockSetupStatus>('bedrock_store_login_status', { name }),
  bedrockAccountStatus: (name: string) => request<{ signed_in: boolean; platform: string }>('bedrock_account_status', { name }),
  systemNotify: (title: string, body: string) => request<{ sent: boolean }>('system_notify', { title, body }),
  overlayState: () => request<OverlayState>('overlay_state'),
  recordingStart: (instanceName: string) => request<RecordingStatus>('recording_start', { instance_name: instanceName }),
  recordingStop: () => request<RecordingStatus>('recording_stop'),
  recordingStatus: () => request<RecordingStatus>('recording_status'),
  clipBufferStart: (instanceName: string) => request<ClipBufferStatus>('clip_buffer_start', { instance_name: instanceName }),
  clipBufferStop: () => request<ClipBufferStatus>('clip_buffer_stop'),
  clipBufferStatus: () => request<ClipBufferStatus>('clip_buffer_status'),
  clipSave: () => request<ClipSaveResult>('clip_save'),
  bedrockCancelStoreLogin: (name: string) => request<{ stopped: boolean }>('bedrock_store_login_cancel', { name }),
  bedrockStop: (name: string) => request<{ stopped: boolean }>('bedrock_stop', { name }),
  instanceGroups: () => request<{ groups: string[] }>('instance_groups'),
  instanceIconBlocks: () => request<{ available: boolean; blocks: InstanceIconBlock[] }>('instance_icon_blocks'),
  settingsProfilesList: () => request<{ profiles: SettingsProfile[] }>('settings_profiles_list'),
  settingsProfileSave: (name: string) => request<{ profiles: SettingsProfile[] }>('settings_profile_save', { name }),
  settingsProfileApply: (name: string) => request<{ settings: SettingsInfo; applied: string[] }>('settings_profile_apply', { name }),
  settingsProfileDelete: (name: string) => request<{ profiles: SettingsProfile[] }>('settings_profile_delete', { name }),
  settingsProfileExport: (name: string) => request<{ name: string; file_name: string; json: string }>('settings_profile_export', { name }),
  settingsProfileImport: (json: string, name?: string) => request<{ profiles: SettingsProfile[] }>('settings_profile_import', { json, name }),
  worldBackupList: (name: string) => request<{ backups: WorldBackup[]; schedule: BackupSchedule }>('world_backup_list', { name }),
  worldBackupCreate: (name: string, destination = 'local') => request<{ backup: { backup_id: string; size_bytes: number; files: number; path?: string; dir?: string }; schedule: BackupSchedule }>('world_backup_create', { name, destination }),
  worldBackupRestore: (name: string, backupId: string) => request<{ restored: string[]; backups: WorldBackup[] }>('world_backup_restore', { name, backup_id: backupId }),
  worldBackupDelete: (name: string, backupId: string) => request<{ backups: WorldBackup[] }>('world_backup_delete', { name, backup_id: backupId }),
  worldBackupScheduleGet: (name: string) => request<{ schedule: BackupSchedule }>('world_backup_schedule_get', { name }),
  worldBackupScheduleSet: (name: string, values: Partial<BackupSchedule>, override?: boolean) => request<{ schedule: BackupSchedule }>('world_backup_schedule_set', { name, values, override }),
  systemMetrics: (fresh = false, gameRoot = '') => request<SystemMetricsSnapshot>('system_metrics', { fresh, game_root: gameRoot }),
  modDependencyGraph: (name: string) => request<ModDependencyGraph>('mod_dependency_graph', { name }),
  modRemovalImpact: (name: string, modId: string) => request<{ mod_id: string; breaks: string[] }>('mod_removal_impact', { name, mod_id: modId }),
  exportModpack: (name: string, displayName = '', versionLabel = '') => request<{ path: string; file_name: string; size_bytes: number; indexed_files: number; override_files: number }>('export_modpack', { name, display_name: displayName, version_label: versionLabel }),
  createInstanceGroup: (name: string) => request<{ groups: string[] }>('create_instance_group', { name }),
  renameInstanceGroup: (oldName: string, newName: string) => request<{ groups: string[] }>('rename_instance_group', { old_name: oldName, new_name: newName }),
  bedrockScreenshotsList: (name: string) => request<{ items: BedrockScreenshotItem[] }>('bedrock_screenshots_list', { name }),
  deleteInstanceGroup: (name: string) => request<{ groups: string[] }>('delete_instance_group', { name }),
  updateInstanceProfile: (payload: {
    name: string
    display_name: string
    description: string
    group: string
    icon_file_name?: string
    icon_data?: string
    banner_file_name?: string
    banner_data?: string
    clear_icon?: boolean
    clear_banner?: boolean
    notes?: string
    tags?: string[]
  }) => request<{ instance: InstanceInfo; groups: string[] }>('update_instance_profile', payload),
  instanceLog: (name: string) => request<InstanceLog>('instance_log', { name }),
  instanceFileList: (name: string, directory?: string) =>
    request<{ files: InstanceFile[] }>('instance_file_list', { name, directory }),
  instanceFileRead: (name: string, path: string, encoding?: 'text' | 'base64') =>
    request<InstanceFileReadResult>('instance_file_read', { name, path, encoding }),
  instanceFileWrite: (name: string, path: string, content: string) =>
    request<{ saved: boolean }>('instance_file_write', { name, path, content }),
  instanceFileMkdir: (name: string, path: string) =>
    request<{ created: boolean }>('instance_file_mkdir', { name, path }),
  instanceFileUpload: (name: string, path: string, data: string) =>
    request<{ uploaded: boolean }>('instance_file_upload', { name, path, data }),
  instanceFileDelete: (name: string, path: string) =>
    request<{ removed: boolean }>('instance_file_delete', { name, path }),
  instanceLogArchives: (name: string, offset?: number, limit?: number) =>
    request<{ logs: InstanceLogArchive[]; next_offset: number | null }>('instance_log_archives', { name, offset, limit }),
  instanceLogArchiveRead: (name: string, logId: string, offset?: number, limit?: number) =>
    request<InstanceLogArchiveReadResult>('instance_log_archive_read', { name, log_id: logId, offset, limit }),
  instanceSnapshotList: (name: string, category: string) => request<{ snapshots: ServerSnapshot[]; category: string }>('instance_snapshot_list', { name, category }),
  instanceSnapshotCreate: (name: string, category: string) => request<{ snapshot: ServerSnapshot; snapshots: ServerSnapshot[]; details: InstanceDetails }>('instance_snapshot_create', { name, category }),
  instanceSnapshotRestore: (name: string, category: string, snapshotId: string) => request<{ restored: ServerSnapshot; snapshots: ServerSnapshot[]; details: InstanceDetails }>('instance_snapshot_restore', { name, category, snapshot_id: snapshotId }),
  instanceCompare: (source: string, target: string) => request<InstanceComparison>('instance_compare', { source, target }),
  instancePortChanges: (source: string, target: string, items: PortChangeItem[]) =>
    request<InstancePortResult>('instance_port_changes', { source, target, items }),
  instanceAutotune: (name: string, apply = false, fpsCap = 0, mode: AutotuneMode = 'balanced') =>
    request<AutotuneResult>('instance_autotune', { name, apply, fps_cap: fpsCap, mode }),
  benchmarkRun: (name: string, secs = 120) => request<BenchmarkStart>('benchmark_run', { name, secs }),
  benchmarkStatus: () => request<BenchmarkStatus>('benchmark_status', {}),
  benchmarkHistory: () => request<BenchmarkResult[]>('benchmark_history', {}),
  benchmarkCompare: (a = '', b = '') => request<BenchmarkComparison>('benchmark_compare', { a, b }),
  benchmarkCancel: () => request<{ cancelled: boolean }>('benchmark_cancel', {}),
  instancePins: (name: string) => request<{ pins: InstancePin[] }>('instance_pins_get', { name }),
  instancePinToggle: (name: string, kind: InstancePin['kind'], value: string) =>
    request<{ pinned: boolean; pins: InstancePin[] }>('instance_pin_toggle', { name, kind, value }),
  modsUpdateAllSafe: (instanceName: string, projectTypes: Array<'mod' | 'resourcepack' | 'shader'> = ['mod']) =>
    request<SafeUpdateResult>('mods_update_all_safe', { instance_name: instanceName, project_types: projectTypes }),
  modsUpdateRollback: (instanceName: string, sessionId: string) =>
    request<{ session_id: string; restored: string[]; errors: Array<{ category: string; error: string }>; sessions: SafeUpdateSession[]; details?: InstanceDetails }>('mods_update_rollback', { instance_name: instanceName, session_id: sessionId }),
  modsUpdateSessions: (instanceName: string) =>
    request<{ sessions: SafeUpdateSession[]; instance_name: string }>('mods_update_sessions', { instance_name: instanceName }),
  instanceSnapshotDelete: (name: string, category: string, snapshotId: string) => request<{ removed: boolean; snapshots: ServerSnapshot[]; details: InstanceDetails }>('instance_snapshot_delete', { name, category, snapshot_id: snapshotId }),
  saveInstanceSettings: (name: string, values: Partial<InstanceSettings>) =>
    request<{ settings: InstanceSettings }>('save_instance_settings', { name, values }),
  serverCores: () => request<{ cores: ServerCore[] }>('server_cores'),
  serverCoreVersions: (core: string) => request<{ core: string; versions: string[] }>('server_core_versions', { core }),
  serverPluginCatalogs: () => request<{ catalogs: PluginCatalog[]; active_catalog_id: string }>('server_plugin_catalogs'),
  saveServerPluginCatalogs: (catalogs: PluginCatalog[], activeCatalogId: string) =>
    request<{ catalogs: PluginCatalog[]; active_catalog_id: string }>('save_server_plugin_catalogs', { catalogs, active_catalog_id: activeCatalogId }),
  createServer: (payload: {
    name: string
    display_name: string
    core: string
    version: string
    port: number
    memory: string
    eula_accepted: boolean
    custom_jar_name?: string
    custom_jar_data?: string
  }) => request<{ server: InstanceInfo; instances: InstanceInfo[] }>('server_create', payload),
  serverDetails: (name: string, directory = '') => request<ServerDetails>('server_details', { name, directory }),
  saveServerConfig: (name: string, values: Partial<ServerConfig>) => request<{ config: ServerConfig; server: InstanceInfo }>('server_save_config', { name, values }),
  uploadServerCore: (name: string, fileName: string, data: string) => request<{ path: string; server: InstanceInfo }>('server_upload_core', { name, file_name: fileName, data }),
  downloadServerCore: (name: string, core?: string, version?: string, build?: string, confirmUnverified = false) => request<{ download: { core: string; version: string; build: string; path: string; url: string; sha256: string; trusted_hash: boolean }; server: InstanceInfo }>('server_core_download', { name, core, version, build, confirm_unverified: confirmUnverified }),
  startServer: (name: string) => request<ServerStatus>('server_start', { name }),
  restartServer: (name: string) => request<ServerStatus>('server_restart', { name }),
  stopServer: (name: string) => request<ServerStatus>('server_stop', { name }),
  serverCommand: (name: string, command: string) => request<ServerStatus>('server_command', { name, command }),
  serverStatus: (name: string) => request<ServerStatus>('server_status', { name }),
  serverNetworkDiagnose: (name: string, externalPort: number) => request<ServerNetworkReport>('server_network_diagnose', { name, external_port: externalPort }),
  serverNetworkStatus: (name: string) => request<{ mapping: ServerNetworkMapping }>('server_network_status', { name }),
  serverNetworkPrepare: (name: string) => request<{ prepared: boolean; port: number }>('server_network_prepare', { name, confirmed: true }),
  serverNetworkOpen: (name: string, externalPort: number, observedIp: string) => request<{ mapping: ServerNetworkMapping }>('server_network_open', { name, external_port: externalPort, observed_ip: observedIp, confirmed: true }),
  serverNetworkClose: (name: string) => request<{ mapping: ServerNetworkMapping }>('server_network_close', { name }),
  serverLog: (name: string, since = 0) => request<{ lines: string[]; running: boolean; cursor?: number; reset?: boolean }>('server_log', { name, since }),
  serverFileList: (name: string, directory = '') => request<{ files: ServerFile[] }>('server_file_list', { name, directory }),
  serverFileRead: (name: string, path: string) => request<{ content: string }>('server_file_read', { name, path }),
  serverFileWrite: (name: string, path: string, content: string) => request<{ saved: boolean }>('server_file_write', { name, path, content }),
  serverFileMkdir: (name: string, path: string) => request<{ created: boolean }>('server_file_mkdir', { name, path }),
  serverFileUpload: (name: string, path: string, data: string) => request<{ uploaded: boolean }>('server_file_upload', { name, path, data }),
  serverFileDelete: (name: string, path: string) => request<{ removed: boolean }>('server_file_delete', { name, path }),
  serverPluginSearch: (name: string, query: string, catalogId?: string, sortBy: CatalogSort = 'relevance') => request<{ results: ServerPluginResult[]; catalog_id: string; core: string; version: string }>('server_plugin_search', { name, query, catalog_id: catalogId, sort_by: sortBy }),
  serverPluginDetails: (name: string, projectId: string, catalogId?: string) => request<{ details: ServerPluginResult & Record<string, unknown>; catalog_id: string; core: string; version: string }>('server_plugin_details', { name, project_id: projectId, catalog_id: catalogId }),
  serverPluginUpdates: (name: string) => request<{ updates: ServerPluginUpdate[]; files: ServerFile[] }>('server_plugin_updates', { name }),
  serverPluginUpdate: (name: string, fileName: string, catalogId: string, confirmUnverified = false) => request<{ plugin: { file_name: string; version: string; version_id: string; sha256: string; trusted_hash: boolean; updated?: boolean }; files: ServerFile[]; catalog_id: string }>('server_plugin_update', { name, file_name: fileName, catalog_id: catalogId, confirm_unverified: confirmUnverified }),
  serverPluginInstall: (name: string, projectId: string, catalogId?: string, confirmUnverified = false) => request<{ plugin: { file_name: string; path: string; version: string; sha256: string; trusted_hash: boolean }; files: ServerFile[]; catalog_id: string }>('server_plugin_install', { name, project_id: projectId, catalog_id: catalogId, confirm_unverified: confirmUnverified }),
  serverPluginRemove: (name: string, fileName: string) => request<{ removed: boolean; files: ServerFile[] }>('server_plugin_remove', { name, file_name: fileName }),
  githubPluginSearch: (query = '', page = 1) => request<{ results: GitHubPluginRepository[]; page: number }>('github_plugin_search', { query, page }),
  githubPluginDetails: (owner: string, repo: string) => request<GitHubPluginDetails>('github_plugin_details', { owner, repo }),
  githubPluginInstall: (owner: string, repo: string, replace = false) => request<{ plugin: PluginManifest; plugins: PluginManifest[]; metadata: { full_name: string; version: string; size: number; sha256: string } }>('github_plugin_install', { owner, repo, replace }),
  themeList: () => request<{ themes: LauncherThemePreset[] }>('theme_list'),
  themePreview: (data: string) => request<{ theme: LauncherThemePreset }>('theme_preview', { data }),
  themeSave: (
    theme: Omit<LauncherThemePreset, 'source' | 'version' | 'creators' | 'source_url'>,
    metadata: ThemeArchiveMetadata,
    resourceData: Record<string, string> = {},
    replace = false,
  ) => request<{ theme: LauncherThemePreset; themes: LauncherThemePreset[] }>('theme_save', { theme, metadata, resource_data: resourceData, replace }),
  themeImport: (data: string, replace = false) => request<{ theme: LauncherThemePreset; themes: LauncherThemePreset[] }>('theme_import', { data, replace }),
  themeDelete: (themeId: string) => request<{ removed: boolean; themes: LauncherThemePreset[] }>('theme_delete', { theme_id: themeId }),
  themeExport: (themeId: string) => request<{ file_name: string; data: string }>('theme_export', { theme_id: themeId }),
  githubThemeSearch: (query = '', page = 1) => request<{ results: GitHubThemeRepository[]; page: number }>('github_theme_search', { query, page }),
  githubThemeInstall: (owner: string, repo: string, replace = false) => request<{
    theme: LauncherThemePreset
    themes: LauncherThemePreset[]
    metadata: { full_name: string; version: string; size: number; sha256: string; url: string }
  }>('github_theme_install', { owner, repo, replace }),
  serverSnapshotList: (name: string, category: 'mods' | 'plugins') => request<{ snapshots: ServerSnapshot[]; category: string }>('server_snapshot_list', { name, category }),
  serverSnapshotCreate: (name: string, category: 'mods' | 'plugins') => request<{ snapshot: ServerSnapshot; snapshots: ServerSnapshot[] }>('server_snapshot_create', { name, category }),
  serverSnapshotRestore: (name: string, category: 'mods' | 'plugins', snapshotId: string) => request<{ restored: ServerSnapshot; snapshots: ServerSnapshot[]; files: ServerFile[] }>('server_snapshot_restore', { name, category, snapshot_id: snapshotId }),
  serverSnapshotDelete: (name: string, category: 'mods' | 'plugins', snapshotId: string) => request<{ removed: boolean; snapshots: ServerSnapshot[] }>('server_snapshot_delete', { name, category, snapshot_id: snapshotId }),
  pluginList: () => request<{ plugins: PluginManifest[] }>('plugin_list'),
  pluginInstall: (data: string, enable = false, replace = false) =>
    request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_install', { data, enable, replace }),
  pluginSetEnabled: (pluginId: string, enabled: boolean) =>
    request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_set_enabled', { plugin_id: pluginId, enabled }),
  pluginUninstall: (pluginId: string) =>
    request<{ removed: boolean; plugins: PluginManifest[] }>('plugin_uninstall', { plugin_id: pluginId }),
  pluginNetworkFetch: (pluginId: string, url: string, requestOptions?: PluginNetworkRequest, signal?: AbortSignal) =>
    request<{ value: unknown }>('plugin_network_fetch', { plugin_id: pluginId, url, request: requestOptions }, signal),
  pluginNetworkDns: (pluginId: string, host: string, port?: number, signal?: AbortSignal) =>
    request<{ host: string; port?: number | null; addresses: Array<{ family: string; address: string }> }>('plugin_network_dns', { plugin_id: pluginId, host, port }, signal),
  pluginNetworkPing: (pluginId: string, host: string, port = 25565, timeoutMs = 3000, signal?: AbortSignal) =>
    request<{ host: string; port: number; reachable: boolean; latency_ms: number; error: string }>('plugin_network_ping', { plugin_id: pluginId, host, port, timeout_ms: timeoutMs }, signal),
  pluginNetworkPortCheck: (pluginId: string, host: string, port = 25565, timeoutMs = 3000, signal?: AbortSignal) =>
    request<{ host: string; port: number; reachable: boolean; latency_ms: number; error: string }>('plugin_network_port_check', { plugin_id: pluginId, host, port, timeout_ms: timeoutMs }, signal),
  pluginServerListGet: (pluginId: string, signal?: AbortSignal) => request<{ servers: PluginServer[] }>('plugin_server_list_get', { plugin_id: pluginId }, signal),
  pluginServerListSave: (pluginId: string, servers: readonly PluginServerInput[], signal?: AbortSignal) => request<{ servers: PluginServer[] }>('plugin_server_list_save', { plugin_id: pluginId, servers }, signal),
  pluginServerListAdd: (pluginId: string, server: PluginServerInput, signal?: AbortSignal) => request<{ server: PluginServer; servers: PluginServer[] }>('plugin_server_list_add', { plugin_id: pluginId, server }, signal),
  pluginServerListRemove: (pluginId: string, serverId: string, signal?: AbortSignal) => request<{ removed: boolean; servers: PluginServer[] }>('plugin_server_list_remove', { plugin_id: pluginId, server_id: serverId }, signal),
  pluginStorageGet: (pluginId: string, key: string, signal?: AbortSignal) => request<{ value?: unknown }>('plugin_storage_get', { plugin_id: pluginId, key }, signal),
  pluginStorageSet: (pluginId: string, key: string, value: unknown, signal?: AbortSignal) => request<{ saved: boolean }>('plugin_storage_set', { plugin_id: pluginId, key, value }, signal),
  pluginStorageRemove: (pluginId: string, key: string, signal?: AbortSignal) => request<{ removed: boolean }>('plugin_storage_remove', { plugin_id: pluginId, key }, signal),
  pluginConfigGet: (pluginId: string, key: string, signal?: AbortSignal) => request<{ value?: unknown }>('plugin_config_get', { plugin_id: pluginId, key }, signal),
  pluginConfigSet: (pluginId: string, key: string, value: unknown, signal?: AbortSignal) => request<{ saved: boolean }>('plugin_config_set', { plugin_id: pluginId, key, value }, signal),
  pluginConfigRemove: (pluginId: string, key: string, signal?: AbortSignal) => request<{ removed: boolean }>('plugin_config_remove', { plugin_id: pluginId, key }, signal),
  pluginFileList: (pluginId: string, directory = '') => request<{ files: string[] }>('plugin_file_list', { plugin_id: pluginId, directory }),
  pluginFileRead: (pluginId: string, path: string) => request<{ content: string }>('plugin_file_read', { plugin_id: pluginId, path }),
  pluginFileWrite: (pluginId: string, path: string, content: string) => request<{ saved: boolean }>('plugin_file_write', { plugin_id: pluginId, path, content }),
  pluginFileRemove: (pluginId: string, path: string) => request<{ removed: boolean }>('plugin_file_remove', { plugin_id: pluginId, path }),
  pluginDatabaseQuery: (pluginId: string, sql: string, parameters: readonly unknown[] = [], signal?: AbortSignal) => request<{ rows: Record<string, unknown>[] }>('plugin_database_query', { plugin_id: pluginId, sql, parameters }, signal),
  pluginDatabaseExecute: (pluginId: string, sql: string, parameters: readonly unknown[] = [], signal?: AbortSignal) => request<{ changes: number }>('plugin_database_execute', { plugin_id: pluginId, sql, parameters }, signal),
  pluginSecurityStatus: () => request<{ plugins: PluginManifest[]; publishers: Array<Record<string, unknown>> }>('plugin_security_status'),
  pluginPermissionGrantsSet: (pluginId: string, permissions: readonly PluginPermission[]) => request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_permission_grants_set', { plugin_id: pluginId, permissions }),
  pluginLocalUntrustedExecution: (pluginId: string, allowed: boolean) => request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_local_untrusted_execution', { plugin_id: pluginId, allowed }),
  pluginPublisherPin: (keyId: string, publicKey: string) => request<{ plugins: PluginManifest[]; publishers: Array<Record<string, unknown>>; publisher: Record<string, unknown> }>('plugin_publisher_pin', { key_id: keyId, public_key: publicKey }),
  pluginPublisherUnpin: (keyId: string) => request<{ plugins: PluginManifest[]; publishers: Array<Record<string, unknown>>; key_id: string; unpinned: boolean }>('plugin_publisher_unpin', { key_id: keyId }),
  pluginPublisherRevocationAuthoritySet: (keyId: string, enabled: boolean) => request<{ plugins: PluginManifest[]; publishers: Array<Record<string, unknown>> }>('plugin_publisher_revocation_authority_set', { key_id: keyId, enabled }),
  pluginRevocationsImport: (documentJson: string) => request<{
    imported: { sequence: number; authority_key_id: string; revoked_plugins: string[]; revoked_publishers: string[] }
    plugins: PluginManifest[]
    publishers: Array<Record<string, unknown>>
  }>('plugin_revocations_import', { document_json: documentJson }),
  pluginLocalRevoke: (pluginId: string, reason = '') => request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_local_revoke', { plugin_id: pluginId, reason }),
  pluginLocalUnrevoke: (pluginId: string) => request<{ plugin: PluginManifest; plugins: PluginManifest[] }>('plugin_local_unrevoke', { plugin_id: pluginId }),
  pluginApiSource: (pluginId: string, signal?: AbortSignal) => request<{ manifest: RuntimePluginManifest; entrypoint: string; source: string; package_sha256: string }>('plugin_api_source', { plugin_id: pluginId }, signal),
  pluginApiRuntimeInfo: (pluginId: string, signal?: AbortSignal) => request<RuntimeInfo>('plugin_api_runtime_info', { plugin_id: pluginId }, signal),
  pluginApiCapabilities: (pluginId: string, signal?: AbortSignal) => request<{ plugin_id: string; api_version: string; capabilities: string[]; sandbox_profile: string }>('plugin_api_capabilities', { plugin_id: pluginId }, signal),
  pluginApiQuotaUsage: (pluginId: string, signal?: AbortSignal) => request<{ plugin_id: string; totals: { bytes: number; files: number }; directories: Record<string, { bytes: number; files: number }> }>('plugin_api_quota_usage', { plugin_id: pluginId }, signal),
  pluginApiPermissionsGet: (pluginId: string, signal?: AbortSignal) => request<PermissionsSummary>('plugin_api_permissions_get', { plugin_id: pluginId }, signal),
  pluginApiPermissionsSet: (pluginId: string, permissions: readonly string[], signal?: AbortSignal) => request<{ plugin: PluginManifest; permissions: PermissionsSummary }>('plugin_api_permissions_set', { plugin_id: pluginId, permissions }, signal),
  pluginApiAuthorize: (pluginId: string, permission: PluginPermission, signal?: AbortSignal) => request<{ authorized: boolean }>('plugin_api_authorize', { plugin_id: pluginId, permission }, signal),
  pluginApiOpenExternal: (pluginId: string, url: string, signal?: AbortSignal) => request<{ opened: boolean }>('plugin_api_open_external', { plugin_id: pluginId, url }, signal),
  openExternal: (url: string, signal?: AbortSignal) => request<{ opened: boolean }>('open_external', { url }, signal),
  checkRemoteRelease: (signal?: AbortSignal) => request<RemoteReleaseInfo>('check_remote_release', {}, signal),
  installRemoteRelease: (payload: { url: string; sha256: string; version?: string }, signal?: AbortSignal) =>
    request<{ installed: boolean; version: string }>('install_remote_release', payload, signal),
  pluginApiFilesList: (pluginId: string, scope: 'plugin' | 'instance' | 'launcher-root-readonly', directory = '', instanceName = '', signal?: AbortSignal) =>
    request<{ files: PluginFileInfo[] }>('plugin_api_files_list', { plugin_id: pluginId, scope, directory, instance_name: instanceName }, signal),
  pluginApiFilesRead: (pluginId: string, scope: 'plugin' | 'instance' | 'launcher-root-readonly', path: string, instanceName = '', signal?: AbortSignal) =>
    request<{ content: string }>('plugin_api_files_read', { plugin_id: pluginId, scope, path, instance_name: instanceName }, signal),
  pluginApiFilesWrite: (pluginId: string, scope: 'plugin' | 'instance', path: string, content: string, instanceName = '', signal?: AbortSignal) =>
    request<{ saved: boolean }>('plugin_api_files_write', { plugin_id: pluginId, scope, path, content, instance_name: instanceName }, signal),
  pluginApiFilesRemove: (pluginId: string, scope: 'plugin' | 'instance', path: string, instanceName = '', signal?: AbortSignal) =>
    request<{ removed: boolean }>('plugin_api_files_remove', { plugin_id: pluginId, scope, path, instance_name: instanceName }, signal),
  pluginApiConfigProjectedRead: <T = Record<string, unknown>>(pluginId: string, schemaId: string, signal?: AbortSignal) =>
    request<{ schema_id: string; data: T; removed_fields: string[] }>('plugin_api_config_projected_read', { plugin_id: pluginId, schema_id: schemaId }, signal),
  pluginHttpRequest: (pluginId: string, requestPayload: HttpRequest, signal?: AbortSignal) =>
    request<HttpResponse>('plugin_http_request', { plugin_id: pluginId, request: requestPayload }, signal),
  pluginApiInstancesList: (pluginId: string, signal?: AbortSignal) =>
    request<{ instances: ProcessMetricsResponse['instance'][] }>('plugin_api_instances_list', { plugin_id: pluginId }, signal),
  pluginApiProcessMetrics: (pluginId: string, instanceName: string, signal?: AbortSignal) =>
    request<ProcessMetricsResponse>('plugin_api_process_metrics', { plugin_id: pluginId, instance_name: instanceName }, signal),
  pluginApiProxyRoutesGet: (pluginId: string, signal?: AbortSignal) =>
    request<{ routes: ProxyRoutePolicy[] }>('plugin_api_proxy_routes_get', { plugin_id: pluginId }, signal),
  pluginApiProxyRoutesSave: (pluginId: string, routes: ProxyRoutePolicy[], signal?: AbortSignal) =>
    request<{ routes: ProxyRoutePolicy[] }>('plugin_api_proxy_routes_save', { plugin_id: pluginId, routes }, signal),
  pluginApiProxyRoutesAdd: (pluginId: string, route: Omit<ProxyRoutePolicy, 'id'> & { id?: string }, signal?: AbortSignal) =>
    request<{ route: ProxyRoutePolicy; routes: ProxyRoutePolicy[] }>('plugin_api_proxy_routes_add', { plugin_id: pluginId, route }, signal),
  pluginApiProxyRoutesRemove: (pluginId: string, routeId: string, signal?: AbortSignal) =>
    request<{ removed: boolean; routes: ProxyRoutePolicy[] }>('plugin_api_proxy_routes_remove', { plugin_id: pluginId, route_id: routeId }, signal),
  removeInstanceAsset: (name: string, kind: string, path: string) =>
    request<InstanceDetails>('remove_instance_asset', { name, kind, path }),
  toggleMod: (name: string, path: string, enabled: boolean) => request<InstanceDetails>('toggle_mod', { name, path, enabled }),
  modsRemoveFiles: (name: string, paths: string[]) =>
    request<{ removed: string[]; failed: Array<{ path: string; error: string }>; details: InstanceDetails }>('mods_remove_files', { name, paths }),
  modProfilesGet: (name: string) => request<ModProfilesData>('mod_profiles_get', { name }),
  modProfilesSave: (name: string, profile: string) => request<ModProfilesData>('mod_profiles_save', { name, profile }),
  modProfilesApply: (name: string, profile: string) =>
    request<ModProfilesData & { changed: number }>('mod_profiles_apply', { name, profile }),
  modProfilesDelete: (name: string, profile: string) => request<ModProfilesData>('mod_profiles_delete', { name, profile }),
  worldImportBegin: (name: string, kind: 'archive' | 'folder', label: string) =>
    request<{ upload_id: string; chunk_bytes: number }>('world_import_begin', { name, kind, label }),
  worldImportChunk: (name: string, uploadId: string, path: string, offset: number, data: string) =>
    request<{ bytes: number; files: number }>('world_import_chunk', { name, upload_id: uploadId, path, offset, data }),
  worldImportFinish: (name: string, uploadId: string) =>
    request<{ imported: string[]; details: InstanceDetails }>('world_import_finish', { name, upload_id: uploadId }),
  worldImportCancel: (name: string, uploadId: string) =>
    request<{ cancelled: boolean }>('world_import_cancel', { name, upload_id: uploadId }),
  worldImportPath: (name: string, path: string) =>
    request<{ imported: string[] }>('world_import_path', { name, path }),
  worldRename: (name: string, world: string, newName: string) =>
    request<{ details: InstanceDetails; renamed: string }>('world_rename', { name, world, new_name: newName }),
  worldCopy: (name: string, world: string, newName?: string) =>
    request<{ details: InstanceDetails; copied: string; name: string }>('world_copy', { name, world, new_name: newName }),
  worldDelete: (name: string, world: string) =>
    request<{ details: InstanceDetails; deleted: string }>('world_delete', { name, world }),
  modAuditPrepare: (instanceName: string, path: string, signal?: AbortSignal) =>
    request<ModAuditPrepareResult>('mod_audit_prepare', { instance_name: instanceName, path }, signal),
  modAuditAccept: (sessionId: string, signal?: AbortSignal) =>
    request<{ report: ModAuditReport }>('mod_audit_accept', { session_id: sessionId }, signal),
  modAuditCancel: (sessionId: string) =>
    request<{ session_id: string; cancelled: boolean; sources_wiped: boolean }>('mod_audit_cancel', { session_id: sessionId }),
  modAuditStatus: (sessionId: string) =>
    request<{ session_id: string; state: string; sources_wiped: boolean; report?: ModAuditReport }>('mod_audit_status', { session_id: sessionId }),
  importAsset: (name: string, kind: string, fileName: string, data: string) =>
    request<InstanceDetails>('import_asset', { name, kind, file_name: fileName, data }),
  install: (payload: {
    version: string
    loader: LoaderId
    loader_version?: string
    instance_name?: string
    memory?: string
    java_path?: string
    no_assets?: boolean
    replace_existing?: boolean
    fail_if_exists?: boolean
  }) => request<{ version_id: string; instance_dir: string; instances: InstanceInfo[] }>('install', payload),
  repairInstanceVersion: (name: string, options: { version?: string; loader?: LoaderId; loader_version?: string } = {}) =>
    request<{ version_id: string; instance_dir: string; instances: InstanceInfo[] }>('instance_repair_version', { instance_name: name, ...options }),
  instanceVersions: (name: string, signal?: AbortSignal) =>
    request<InstanceVersionsPayload>('instance_versions', { name }, signal),
  instanceVersionOverrideSave: (name: string, overrides: Record<string, string>) =>
    request<{ settings: InstanceSettings }>('instance_version_override_save', { name, overrides }),
  instanceVersionImport: (name: string, fileName: string, data: string) =>
    request<{ version_id: string; instances: InstanceInfo[] }>('instance_version_import', { name, file_name: fileName, data }),
  instanceUpgradePlan: (name: string, payload: { version: string; loader?: LoaderId; loader_version?: string }) =>
    request<InstanceUpgradePlan>('instance_upgrade_plan', { instance_name: name, ...payload }),
  instanceUpgradeApply: (name: string, payload: { version: string; loader?: LoaderId; loader_version?: string; backup_worlds?: boolean }) =>
    request<InstanceUpgradeReport>('instance_upgrade_apply', { instance_name: name, ...payload }),
  shaderAnalyze: (name: string, shader: string, signal?: AbortSignal) =>
    request<ShaderAnalyzeResult>('shader_analyze', { name, shader }, signal),
  shaderBenchmarkStart: (name: string, shader: string) =>
    request<{ started: boolean }>('shader_benchmark_start', { name, shader }),
  shaderBenchmarkStatus: (name: string, signal?: AbortSignal) =>
    request<ShaderBenchmarkState>('shader_benchmark_status', { name }, signal),
  launch: (payload: {
    version: string
    loader: LoaderId
    loader_version?: string
    instance_name?: string
    memory?: string
    java_path?: string
    account?: string
    profile_id?: string
    no_assets?: boolean
  }) => request<{ exit_code: number; logs: string[]; version_id: string; crash?: CrashReport; repair?: AutoRepairReport | null }>('launch', payload),
  launchInstance: (name: string, options: { world?: string; server?: string; account?: string; profile_id?: string; native_bridge?: boolean } = {}) =>
    request<{ exit_code: number; logs: string[]; version_id: string; crash?: CrashReport; repair?: AutoRepairReport | null }>('launch_instance', { name, ...options }),
  /** одноразовый токен запуска Java Edition (после чтения ядро его стирает) */
  /** статус завершившейся игры: код выхода, хвост лога, разбор краша */
  autoRepairDiagnose: (payload: { instance_name: string; exit_code?: number | null; error?: string; manual?: boolean }) =>
    request<AutoRepairReport>('auto_repair_diagnose', payload),
  autoRepairApply: (instanceName: string, fixes: AutoRepairFix[], id?: string) =>
    request<{ instance_name: string; results: AutoRepairResult[]; instances: InstanceInfo[] }>('auto_repair_apply', { instance_name: instanceName, fixes }, undefined, id),
  autoRepairMute: (kinds: string[], muted = true) =>
    request<{ settings: SettingsInfo }>('auto_repair_mute', { kinds, muted }),
  openFolder: (path?: string) => request<{ opened: boolean }>('open_folder', { path }),
  modsSearch: (payload: { query: string; instance_name?: string; game_version?: string; loader?: string; category?: string; server_core?: string; project_type?: ProjectType; catalog_id?: string; sort_by?: CatalogSort; page?: number; limit?: number }) =>
    request<{ results: ModResult[]; page?: number; page_size?: number; total?: number | null; has_more?: boolean; instance_name: string; game_version: string; loader: string; server_core?: string; catalog_id?: string }>('mods_search', payload),
  modsDetails: (payload: { project_id: string; instance_name?: string; game_version?: string; loader?: string; server_core?: string; project_type?: ProjectType; catalog_id?: string }) =>
    request<{ details: Record<string, unknown>; compatible_versions: { id: string; version_number: string; name: string; date_published: string; game_versions: string[]; loaders: string[] }[]; catalog_id: string }>('mods_details', payload),
  modsCheckUpdates: (instanceName: string, projectType: Exclude<ProjectType, 'plugin' | 'modpack'>, catalogId?: string) =>
    request<{ updates: ResourceUpdate[]; errors?: string[]; project_type: ProjectType; instance_name: string; catalog_id: string }>('mods_check_updates', { instance_name: instanceName, project_type: projectType, catalog_id: catalogId }),
  modsUpdate: (payload: { project_id: string; version_id: string; instance_name: string; project_type?: Exclude<ProjectType, 'plugin' | 'modpack'>; world_name?: string; catalog_id?: string; confirm_unverified?: boolean }) =>
    request<{ project_id: string; name: string; version: string; version_id: string; file_name: string; dependencies: Array<Record<string, unknown>>; details: InstanceDetails; instance_name: string }>('mods_update', payload),
  modsInstall: (payload: {
    project_id: string
    instance_name: string
    project_type?: ProjectType
    world_name?: string
    catalog_id?: string
    version?: string
    version_id?: string
    display_name?: string
    confirm_unverified?: boolean
    preflight_only?: boolean
    game_version?: string
    loader?: string
    loader_version?: string
  }) => request<{ file_name?: string; path?: string; details?: InstanceDetails; trusted_hash?: boolean; preflight?: boolean; version_id?: string; dependencies?: Array<Record<string, unknown>> | ModpackDependencyRequirements }>('mods_install', payload),
  modsRemove: (payload: {
    project_id: string
    instance_name: string
    project_type?: ProjectType
    catalog_id?: string
  }) => request<{ removed: number; instance_name: string; details: InstanceDetails }>('mods_remove', payload),
  importModpack: (payload: {
    instance_name: string
    file_name: string
    data: string
    confirm_unverified?: boolean
    preflight_only?: boolean
    game_version?: string
    loader?: string
    loader_version?: string
  }) =>
    request<{ file_name?: string; path?: string; details?: InstanceDetails; files?: string[]; preflight?: boolean; dependencies?: ModpackDependencyRequirements }>('modpack_import', payload),
  graphicsDiagnostics: () => request<Record<string, unknown>>('graphics_diagnostics'),
  skinsList: () => request<{ skins: SkinInfo[] }>('skins_list'),
  skinsImport: (fileName: string, data: string, model: 'classic' | 'slim') => request<{ skin: SkinInfo }>('skins_import', { file_name: fileName, data, model }),
  skinsExport: (fileName: string, data: string) => request<SkinExportResult>('skins_export', { file_name: fileName, data }),
  skinProfile: (accountId: string) => request<SkinProfile>('skin_profile', { account_id: accountId }),
  applySkin: (accountId: string, skinId: string, model: 'classic' | 'slim') => request<{ ok: boolean }>('apply_skin', { account_id: accountId, skin_id: skinId, model }),
  clearSkin: (accountId: string) => request<{ ok: boolean }>('clear_skin', { account_id: accountId }),
  applyCape: (accountId: string, capeId: string) => request<{ ok: boolean }>('apply_cape', { account_id: accountId, cape_id: capeId }),
  clearCape: (accountId: string) => request<{ ok: boolean }>('clear_cape', { account_id: accountId }),
  openSkinsFolder: () => request<{ opened: boolean }>('open_skins_folder'),
  skinsFolder: () => request<{ path: string }>('skins_folder'),
  importWallpaper: (fileName: string, data: string) => request<{ settings: SettingsInfo }>('wallpaper_import', { file_name: fileName, data }),
  clearWallpaper: () => request<{ settings: SettingsInfo }>('wallpaper_clear'),
  fileUrl: (path: string) => (inTauri() ? convertFileSrc(path) : path),
}
