<script setup lang="ts">
import { onBeforeUnmount, onMounted, ref } from 'vue'

const props = withDefaults(defineProps<{ level?: number }>(), { level: 0 })

const path = ref('')
const opacity = ref(0.4)
let frame = 0
let amplitude = 0

function build(now: number) {
  const time = now / 1000
  const target = Math.min(1, Math.max(0, props.level / 100))
  amplitude += (target - amplitude) * 0.16
  const steps = 48
  const points: string[] = []
  for (let i = 0; i <= steps; i++) {
    const angle = (i / steps) * Math.PI * 2
    const wave = Math.sin(3 * angle + time * 3.1) * (0.32 + 0.38 * amplitude)
      + Math.sin(5 * angle - time * 2.2) * 0.22
    const radius = 28 + (2 + amplitude * 8) * wave
    const x = 40 + Math.cos(angle) * radius
    const y = 40 + Math.sin(angle) * radius
    points.push(`${i === 0 ? 'M' : 'L'}${x.toFixed(1)} ${y.toFixed(1)}`)
  }
  path.value = `${points.join(' ')}Z`
  opacity.value = 0.4 + amplitude * 0.55
  frame = requestAnimationFrame(build)
}

onMounted(() => {
  frame = requestAnimationFrame(build)
})
onBeforeUnmount(() => {
  cancelAnimationFrame(frame)
})
</script>

<template>
  <svg class="running-ring" viewBox="0 0 80 80" aria-hidden="true">
    <path :d="path" :style="{ opacity }" />
  </svg>
</template>
