<script setup lang="ts">
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from 'vue'
import Icon from './Icon.vue'
import { composedBlockIcon } from '../services/blockIcon'
import type { InstanceIconBlock } from '../types'

const props = withDefaults(
  defineProps<{
    blocks: InstanceIconBlock[]
    modelValue: string
    loading?: boolean
  }>(),
  { loading: false },
)

const emit = defineEmits<{ 'update:modelValue': [value: string] }>()

const open = ref(false)
const root = ref<HTMLElement | null>(null)
const pop = ref<HTMLElement | null>(null)
const query = ref('')
const popStyle = ref<Record<string, string>>({})

const selected = computed(() => props.blocks.find((block) => block.id === props.modelValue))

const composedIcons = ref<Map<string, string>>(new Map())
let composeCancelled = false

async function composeIcons(blocks: InstanceIconBlock[]) {
  for (const block of blocks) {
    if (composeCancelled) return
    const url = await composedBlockIcon(block)
    if (composeCancelled) return
    const next = new Map(composedIcons.value)
    next.set(block.id, url)
    composedIcons.value = next
  }
}

watch(
  () => props.blocks,
  (blocks) => {
    void composeIcons(blocks)
  },
  { immediate: true },
)

function iconFor(block: InstanceIconBlock): string {
  return composedIcons.value.get(block.id) || block.data_url
}

const selectedIcon = computed(() => (selected.value ? iconFor(selected.value) : ''))
const filtered = computed(() => {
  const term = query.value.trim().toLowerCase()
  const list = term ? props.blocks.filter((block) => block.name.toLowerCase().includes(term) || block.id.includes(term)) : props.blocks
  return list.slice(0, 120)
})

function choose(blockId: string) {
  emit('update:modelValue', blockId)
  open.value = false
}

function toggle() {
  open.value = !open.value
  if (open.value) query.value = ''
}

function placePopup() {
  const trigger = root.value
  if (!trigger) return
  const rect = trigger.getBoundingClientRect()
  const width = Math.max(Math.round(rect.width), 320)
  const left = Math.max(8, Math.min(rect.left, window.innerWidth - width - 8))
  const below = Math.max(0, window.innerHeight - rect.bottom - 12)
  const above = Math.max(0, rect.top - 12)
  const height = Math.max(320, Math.min(460, Math.max(below, above)))
  const openAbove = below < 320 && above > below
  const top = openAbove
    ? Math.max(8, rect.top - height - 8)
    : Math.min(window.innerHeight - height - 8, rect.bottom + 8)
  popStyle.value = {
    top: `${Math.round(top)}px`,
    left: `${Math.round(left)}px`,
    width: `${width}px`,
    maxHeight: `${Math.round(height)}px`,
    transformOrigin: openAbove ? 'bottom left' : 'top left',
  }
}

function onDocumentPointer(event: MouseEvent) {
  const target = event.target as Node
  if (root.value?.contains(target) || pop.value?.contains(target)) return
  open.value = false
}

function onDocumentKeydown(event: KeyboardEvent) {
  if (event.key === 'Escape' && open.value) {
    open.value = false
    event.stopPropagation()
  }
}

function onWindowResize() {
  if (open.value) placePopup()
}

watch(
  open,
  (value) => {
    if (value) {
      query.value = ''
      void nextTick(placePopup)
    }
  },
)

onMounted(() => {
  document.addEventListener('mousedown', onDocumentPointer)
  document.addEventListener('keydown', onDocumentKeydown, true)
  window.addEventListener('resize', onWindowResize)
})
onBeforeUnmount(() => {
  document.removeEventListener('mousedown', onDocumentPointer)
  document.removeEventListener('keydown', onDocumentKeydown, true)
  window.removeEventListener('resize', onWindowResize)
  composeCancelled = true
})
</script>

<template>
  <div ref="root" class="block-icon-picker">
    <button
      type="button"
      class="block-icon-trigger"
      :class="{ 'block-icon-trigger--open': open }"
      :aria-expanded="open"
      aria-haspopup="dialog"
      @click="toggle"
    >
      <span class="block-icon-trigger-mark">
        <img v-if="selected" :src="selectedIcon" :alt="selected.name" />
        <Icon v-else name="instances" :size="19" />
      </span>
      <span class="block-icon-trigger-copy">
        <strong>{{ selected ? selected.name : 'По умолчанию' }}</strong>
      </span>
      <Icon name="arrow-down" :size="14" class="block-icon-trigger-caret" :class="{ 'block-icon-trigger-caret--open': open }" />
    </button>

    <Teleport to="body">
    <Transition name="block-icon-pop">
      <div v-if="open" ref="pop" class="block-icon-pop" :style="popStyle" role="dialog" aria-label="Выбор иконки-блока">
        <label class="block-icon-search">
          <Icon name="search" :size="13" />
          <input v-model="query" type="text" placeholder="Найти блок…" spellcheck="false" />
        </label>
        <div class="block-icon-grid" role="radiogroup" aria-label="Иконка экземпляра">
          <button
            type="button"
            class="block-icon-choice"
            :class="{ 'block-icon-choice--active': !modelValue }"
            role="radio"
            :aria-checked="!modelValue"
            @click="choose('')"
          >
            <span class="block-icon-default"><Icon name="instances" :size="18" /></span>
            <small>По умолчанию</small>
          </button>
          <button
            v-for="block in filtered"
            :key="block.id"
            type="button"
            class="block-icon-choice"
            :class="{ 'block-icon-choice--active': modelValue === block.id }"
            role="radio"
            :aria-checked="modelValue === block.id"
            :title="block.name"
            @click="choose(block.id)"
          >
            <img :src="iconFor(block)" :alt="block.name" loading="lazy" />
            <small>{{ block.name }}</small>
          </button>
        </div>
        <p v-if="loading" class="muted block-picker-hint">Читаю текстуры блоков…</p>
        <p v-else-if="!blocks.length" class="muted block-picker-hint">Установите Minecraft, чтобы загрузить текстуры блоков.</p>
        <p v-else-if="!filtered.length" class="muted block-picker-hint">Блоков по запросу «{{ query }}» не нашлось.</p>
      </div>
    </Transition>
    </Teleport>
  </div>
</template>
