<script setup lang="ts">
import { onBeforeUnmount, onMounted, ref, computed } from 'vue'
import { bridge, type BenchmarkComparison, type BenchmarkResult, type BenchmarkStatus } from '../services/bridge'
import Icon from './Icon.vue'

const props = defineProps<{ instance: string }>()

const emit = defineEmits<{
  (event: 'close'): void
  (event: 'toast', message: string): void
}>()

type View = 'intro' | 'running' | 'result' | 'history'

const view = ref<View>('intro')
const busy = ref(false)
const status = ref<BenchmarkStatus | null>(null)
const result = ref<BenchmarkResult | null>(null)
const comparison = ref<BenchmarkComparison | null>(null)
const history = ref<BenchmarkResult[]>([])
const error = ref('')
let timer = 0

const stage = computed(() => status.value?.stage || 'Прогон')
const detail = computed(() => status.value?.detail || '')
const elapsed = computed(() => Math.max(0, status.value?.elapsed || 0))
const budget = computed(() => status.value?.secs || 120)
const progress = computed(() => Math.min(100, Math.round((elapsed.value / budget.value) * 100)))

const liveRows = computed(() => {
  const item = status.value ?? ({} as BenchmarkStatus)
  return [
    { label: 'FPS', value: Math.round(item.fps || 0) },
    { label: '1% low', value: Math.round(item.fav || 0) },
    { label: 'CPU, %', value: Math.round(item.cpu || 0) },
    { label: 'RAM, МиБ', value: Math.round(item.rss || 0) },
    { label: 'GPU, %', value: Math.round(item.gpu || 0) },
  ]
})

const sparkline = computed(() => {
  const samples = (result.value ? (result.value as unknown as { samples?: Array<[number, number]> }).samples : null)
    || status.value?.samples
    || []
  const points = samples.filter(item => item[1] > 0)
  if (points.length < 2) return ''
  const maxT = points[points.length - 1][0] || 1
  const maxFps = Math.max(60, ...points.map(item => item[1])) * 1.1
  return points
    .map(item => ((item[0] / maxT) * 100).toFixed(2) + ',' + (58 - (item[1] / maxFps) * 54).toFixed(2))
    .join(' ')
})

const statRows = computed(() => {
  const item = result.value
  if (!item) return []
  const rows: Array<{ label: string; value: string }> = []
  rows.push({ label: 'Средний FPS', value: Math.round(item.avg_fps).toLocaleString('ru-RU') })
  rows.push({ label: '1% low', value: Math.round(item.p1_low).toLocaleString('ru-RU') })
  rows.push({ label: 'Минимум FPS', value: Math.round(item.min_fps).toLocaleString('ru-RU') })
  if (item.frames > 0) rows.push({ label: 'Кадров за прогон', value: item.frames.toLocaleString('ru-RU') })
  if ((item.load_ms || 0) > 0) rows.push({ label: 'Загрузка мира', value: ((item.load_ms || 0) / 1000).toFixed(1) + ' с' })
  if ((item.init_ms || 0) > 0) rows.push({ label: 'Старт игры', value: ((item.init_ms || 0) / 1000).toFixed(1) + ' с' })
  if ((item.cpu_avg || 0) > 0) rows.push({ label: 'CPU в среднем', value: Math.round(item.cpu_avg || 0) + ' %' })
  if ((item.rss_mb || 0) > 0) rows.push({ label: 'RAM процесса', value: item.rss_mb + ' МиБ' })
  if ((item.gpu_avg || 0) > 0) rows.push({ label: 'GPU в среднем', value: Math.round(item.gpu_avg || 0) + ' %' })
  if ((item.heap_peak || 0) > 0) rows.push({ label: 'Куча Java, пик', value: item.heap_peak + ' МиБ' })
  if ((item.gc_ms || 0) > 0) rows.push({ label: 'Сборщик мусора', value: Math.round(item.gc_ms || 0) + ' мс' })
  return rows
})

const compareRows = computed(() => {
  const item = comparison.value
  if (!item) return []
  const rows: Array<{ label: string; a: string; b: string; delta: string }> = []
  const push = (label: string, key: string, format: (value: number) => string) => {
    const a = (item.a as unknown as Record<string, number | undefined>)[key]
    const b = (item.b as unknown as Record<string, number | undefined>)[key]
    if (a == null && b == null) return
    const delta = item.delta[key] || 0
    const sign = delta > 0.5 ? '+' : delta < -0.5 ? '-' : '='
    rows.push({ label, a: format(a || 0), b: format(b || 0), delta: sign + format(Math.abs(delta)) })
  }
  push('Средний FPS', 'avg_fps', value => Math.round(value) + ' FPS')
  push('1% low', 'p1_low', value => Math.round(value) + ' FPS')
  push('Загрузка мира', 'load_ms', value => (value / 1000).toFixed(1) + ' с')
  push('CPU', 'cpu_avg', value => Math.round(value) + ' %')
  push('RAM', 'rss_mb', value => Math.round(value) + ' МиБ')
  push('GPU', 'gpu_avg', value => Math.round(value) + ' %')
  return rows
})

const loaderLabel = computed(() => {
  const loader = result.value?.loader || ''
  const names: Record<string, string> = {
    vanilla: 'ванилла',
    fabric: 'Fabric',
    forge: 'Forge',
    quilt: 'Quilt',
    neoforge: 'NeoForge',
  }
  return names[loader] || loader
})

async function start() {
  if (!props.instance || busy.value) return
  busy.value = true
  error.value = ''
  try {
    await bridge.benchmarkRun(props.instance)
    view.value = 'running'
    schedulePolling()
  } catch (cause) {
    error.value = cause instanceof Error ? cause.message : String(cause)
    emit('toast', error.value)
  } finally {
    busy.value = false
  }
}

async function refresh() {
  try {
    const item = await bridge.benchmarkStatus()
    status.value = item
    if (item.running) {
      if (view.value !== 'running' && view.value !== 'intro') view.value = 'running'
      return
    }
    stopPolling()
    if (item.result) {
      result.value = item.result
      view.value = 'result'
      void loadSideData()
    } else if (item.error) {
      error.value = item.error
      emit('toast', item.error)
      view.value = 'intro'
    } else if (view.value === 'running') {
      view.value = 'intro'
    }
  } catch {
    // статус недоступен, ждём следующий тик
  }
}

function schedulePolling() {
  stopPolling()
  timer = window.setInterval(refresh, 1000)
}

function stopPolling() {
  if (timer) {
    window.clearInterval(timer)
    timer = 0
  }
}

async function cancel() {
  try {
    await bridge.benchmarkCancel()
    emit('toast', 'Останавливаю прогон')
  } catch (cause) {
    emit('toast', cause instanceof Error ? cause.message : String(cause))
  }
}

async function loadSideData() {
  try {
    const rows = await bridge.benchmarkHistory()
    history.value = Array.isArray(rows) ? rows : []
    if (history.value.length >= 2) {
      comparison.value = await bridge.benchmarkCompare()
    }
  } catch {
    // история не критична
  }
}

function openHistory() {
  void loadSideData()
  view.value = 'history'
}

async function runAgain() {
  comparison.value = null
  result.value = null
  await start()
}

function stamp(at: number): string {
  return new Date(at).toLocaleString('ru-RU', {
    day: 'numeric',
    month: 'short',
    hour: '2-digit',
    minute: '2-digit',
  })
}

onMounted(async () => {
  const item = await bridge.benchmarkStatus().catch(() => null)
  status.value = item
  if (item?.running) {
    view.value = 'running'
    schedulePolling()
  } else if (item?.result) {
    result.value = item.result
    view.value = 'result'
    void loadSideData()
  }
})

onBeforeUnmount(stopPolling)
</script>

<template>
  <div class="dialog-scrim" role="presentation" @click.self="emit('close')">
    <section class="dialog-card benchmark-card" role="dialog" tabindex="-1" aria-modal="true" aria-label="Бенчмарк">
      <div class="dialog-icon"><Icon name="speed" :size="18" /></div>
      <div class="dialog-copy">
        <div class="dialog-heading">
          <div>
            <h2>Бенчмарк</h2>
          </div>
          <button class="icon-button" type="button" aria-label="Закрыть" @click="emit('close')">
            <Icon name="close" :size="16" />
          </button>
        </div>

        <template v-if="view === 'intro'">
          <p class="benchmark-note">
            Создам временный мир «Nivora Benchmark» (суперплоскость, фиксированный сид), запущу
            {{ props.instance || 'экземпляр' }} с телеметрией и замерю реальные FPS, загрузку мира,
            CPU и GPU. Прогон длится около двух минут, после этого игра закроется, а мир удалится.
          </p>
          <p v-if="error" class="benchmark-error">{{ error }}</p>
          <div class="benchmark-actions">
            <button class="benchmark-ghost" type="button" @click="openHistory">История</button>
            <button class="benchmark-run" type="button" :disabled="busy || !props.instance" @click="start">
              {{ busy ? 'Запускаю…' : 'Запустить прогон' }}
            </button>
          </div>
        </template>

        <template v-else-if="view === 'running'">
          <div class="benchmark-stage">
            <strong>{{ stage }}</strong>
            <span>{{ detail }}</span>
          </div>
          <div class="benchmark-progress">
            <i :style="{ width: progress + '%' }" />
          </div>
          <div class="benchmark-meta">
            <span>{{ Math.floor(elapsed / 60) }}:{{ String(Math.floor(elapsed % 60)).padStart(2, '0') }} из {{ Math.floor(budget / 60) }}:00</span>
            <button class="benchmark-ghost" type="button" @click="cancel">Остановить</button>
          </div>
          <div class="benchmark-live">
            <div v-for="row in liveRows" :key="row.label" class="benchmark-live-item">
              <b>{{ row.value }}</b>
              <span>{{ row.label }}</span>
            </div>
          </div>
        </template>

        <template v-else-if="view === 'result' && result">
          <p class="benchmark-verdict">{{ result.verdict }}</p>
          <div class="benchmark-chips">
            <span class="benchmark-chip">{{ loaderLabel }}</span>
            <span v-if="(result.mods_loaded || 0) > 0" class="benchmark-chip">{{ result.mods_loaded }} модов</span>
            <span class="benchmark-chip">{{ result.version }}</span>
          </div>
          <svg v-if="sparkline" class="benchmark-spark" viewBox="0 0 100 60" preserveAspectRatio="none" aria-hidden="true">
            <polyline :points="sparkline" fill="none" stroke="var(--blue)" stroke-width="1.6" vector-effect="non-scaling-stroke" />
          </svg>
          <div class="benchmark-stats">
            <div v-for="row in statRows" :key="row.label" class="benchmark-stat">
              <span>{{ row.label }}</span>
              <b>{{ row.value }}</b>
            </div>
          </div>
          <p v-for="note in result.notes || []" :key="note" class="benchmark-note">{{ note }}</p>
          <p v-if="result.degraded" class="benchmark-note">{{ result.degraded }}</p>
          <template v-if="compareRows.length && comparison">
            <div class="benchmark-compare-title">Сравнение с прошлым прогоном</div>
            <div class="benchmark-compare">
              <div class="benchmark-compare-row benchmark-compare-head">
                <span />
                <b>{{ stamp(comparison.a.at) }}</b>
                <b>{{ stamp(comparison.b.at) }}</b>
                <span>разница</span>
              </div>
              <div v-for="row in compareRows" :key="row.label" class="benchmark-compare-row">
                <span>{{ row.label }}</span>
                <b>{{ row.a }}</b>
                <b>{{ row.b }}</b>
                <span>{{ row.delta }}</span>
              </div>
            </div>
          </template>
          <div class="benchmark-actions">
            <button class="benchmark-ghost" type="button" @click="openHistory">История</button>
            <button class="benchmark-ghost" type="button" @click="runAgain">Прогнать снова</button>
            <button class="benchmark-run" type="button" @click="emit('close')">Готово</button>
          </div>
        </template>

        <template v-else-if="view === 'history'">
          <p v-if="!history.length" class="benchmark-note">Прогонов пока нет.</p>
          <div v-else class="benchmark-history">
            <div v-for="row in history" :key="row.at" class="benchmark-history-row">
              <span>{{ stamp(row.at) }}</span>
              <b>{{ Math.round(row.avg_fps) }} FPS</b>
              <span>{{ row.instance }} · {{ row.version }}</span>
            </div>
          </div>
          <div class="benchmark-actions">
            <button class="benchmark-ghost" type="button" @click="view = result ? 'result' : 'intro'">Назад</button>
          </div>
        </template>
      </div>
    </section>
  </div>
</template>

<style scoped>
.benchmark-card {
  max-width: 460px;
}
.benchmark-note {
  margin: 10px 0 0;
  color: var(--text);
  opacity: 0.75;
  font-size: 14px;
  line-height: 1.45;
}
.benchmark-error {
  margin: 10px 0 0;
  color: var(--danger);
  font-size: 13px;
}
.benchmark-verdict {
  margin: 12px 0 0;
  font-size: 15px;
  font-weight: 600;
  color: var(--text);
}
.benchmark-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
  margin-top: 10px;
}
.benchmark-chip {
  background: var(--panel-soft);
  color: var(--text);
  opacity: 0.85;
  border-radius: 999px;
  padding: 3px 10px;
  font-size: 12px;
}
.benchmark-spark {
  width: 100%;
  height: 64px;
  margin-top: 14px;
  border-radius: 10px;
  background: var(--panel-soft);
}
.benchmark-stats {
  display: grid;
  grid-template-columns: repeat(2, minmax(0, 1fr));
  gap: 8px;
  margin-top: 14px;
}
.benchmark-stat {
  display: flex;
  justify-content: space-between;
  align-items: baseline;
  gap: 8px;
  background: var(--panel-soft);
  border-radius: 10px;
  padding: 8px 10px;
  font-size: 13px;
  color: var(--text);
}
.benchmark-stat span {
  opacity: 0.7;
}
.benchmark-stat b {
  font-weight: 600;
}
.benchmark-stage {
  display: grid;
  gap: 4px;
  margin-top: 12px;
}
.benchmark-stage strong {
  font-size: 16px;
  color: var(--text);
}
.benchmark-stage span {
  font-size: 13px;
  color: var(--text);
  opacity: 0.7;
}
.benchmark-progress {
  height: 6px;
  border-radius: 3px;
  background: var(--panel-soft);
  margin-top: 12px;
  overflow: hidden;
}
.benchmark-progress i {
  display: block;
  height: 100%;
  border-radius: 3px;
  background: var(--blue);
  transition: width 0.4s ease;
}
.benchmark-meta {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-top: 8px;
  font-size: 12px;
  color: var(--text);
  opacity: 0.75;
}
.benchmark-live {
  display: grid;
  grid-template-columns: repeat(5, minmax(0, 1fr));
  gap: 6px;
  margin-top: 14px;
}
.benchmark-live-item {
  background: var(--panel-soft);
  border-radius: 10px;
  padding: 8px 4px;
  display: grid;
  gap: 2px;
  text-align: center;
}
.benchmark-live-item b {
  font-size: 16px;
  color: var(--text);
}
.benchmark-live-item span {
  font-size: 11px;
  color: var(--text);
  opacity: 0.65;
}
.benchmark-compare-title {
  margin-top: 16px;
  font-size: 13px;
  color: var(--purple);
}
.benchmark-compare {
  margin-top: 8px;
  display: grid;
  gap: 4px;
}
.benchmark-compare-row {
  display: grid;
  grid-template-columns: minmax(0, 1.2fr) minmax(0, 1fr) minmax(0, 1fr) minmax(0, 0.8fr);
  gap: 6px;
  font-size: 12.5px;
  color: var(--text);
  align-items: baseline;
}
.benchmark-compare-head {
  opacity: 0.65;
  font-size: 11.5px;
}
.benchmark-history {
  display: grid;
  gap: 6px;
  margin-top: 12px;
  max-height: 260px;
  overflow: auto;
}
.benchmark-history-row {
  display: grid;
  grid-template-columns: minmax(0, 1fr) auto minmax(0, 1.4fr);
  gap: 8px;
  align-items: baseline;
  font-size: 13px;
  color: var(--text);
  opacity: 0.85;
}
.benchmark-actions {
  margin-top: 18px;
  display: flex;
  justify-content: flex-end;
  gap: 8px;
}
.benchmark-run {
  background: var(--blue);
  color: #fff;
  border: none;
  border-radius: 10px;
  padding: 9px 16px;
  font-size: 14px;
  cursor: pointer;
}
.benchmark-run:hover {
  background: var(--blue-bright);
}
.benchmark-ghost {
  background: var(--panel-soft);
  color: var(--text);
  border: none;
  border-radius: 10px;
  padding: 9px 14px;
  font-size: 14px;
  cursor: pointer;
}
.benchmark-ghost:hover {
  background: var(--panel-raised);
}
</style>
