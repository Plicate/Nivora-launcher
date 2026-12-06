import { relaunch } from '@tauri-apps/plugin-process'
import type { Ref } from 'vue'
import type { PluginUiTone } from '../../../plugins/api'
import { confirmDialog } from './dialogs'
import { bridge } from './bridge'
import type { RemoteReleaseInfo } from '../types'

export function createLauncherUpdates(deps: {
  updaterBusy: Ref<boolean>
  updaterStatus: Ref<string>
  updaterVersion: Ref<string>
  updaterNotes: Ref<string>
  updaterProgressDownloaded: Ref<number>
  updaterProgressTotal: Ref<number>
  updaterManualUrl: Ref<string>
  showToast: (message: string, tone?: PluginUiTone) => void
  errorMessage: (error: unknown) => string
}) {
  const {
    updaterBusy,
    updaterStatus,
    updaterVersion,
    updaterNotes,
    updaterProgressDownloaded,
    updaterProgressTotal,
    updaterManualUrl,
    showToast,
    errorMessage,
  } = deps
  let pendingUpdate: { url: string; sha256: string; version: string; quitAfter: boolean } | null = null

  function installChannelText(channel: string): string {
    if (channel === 'pacman') return 'Пакет установится автоматически через pacman, система спросит пароль администратора.'
    if (channel === 'rpm') return 'Пакет установится автоматически через rpm, система спросит пароль администратора.'
    if (channel === 'deb') return 'Пакет установится автоматически через dpkg, система спросит пароль администратора.'
    if (channel === 'installer') return 'Установщик скачается, проверится и запустится в тихом режиме, лаунчер закроется.'
    return 'Установщик можно скачать со страницы релизов.'
  }

  function announceUpdate(release: RemoteReleaseInfo) {
    const asset = release.install_asset
    if (asset && asset.sha256) {
      pendingUpdate = {
        url: asset.url,
        sha256: asset.sha256,
        version: release.latest_version,
        quitAfter: release.package_channel === 'installer',
      }
      updaterStatus.value = `Доступна версия ${release.latest_version}. ${installChannelText(release.package_channel)}`
      return
    }
    pendingUpdate = null
    updaterStatus.value = `Доступна версия ${release.latest_version}. Для этой сборки нет пакета с контрольной суммой — установщик можно скачать со страницы релизов.`
  }

function inDesktopTauri(): boolean {
  return typeof window !== 'undefined' && Boolean((window as Window & { __TAURI_INTERNALS__?: unknown }).__TAURI_INTERNALS__)
}

async function checkRemoteReleaseFallback(showToastOnNoUpdate = true): Promise<boolean> {
  const release = await bridge.checkRemoteRelease()
  if (!release.update_available) {
    pendingUpdate = null
    updaterVersion.value = ''
    updaterNotes.value = ''
    updaterManualUrl.value = ''
    updaterStatus.value = `Установлена последняя доступная версия (${release.current_version}).`
    if (showToastOnNoUpdate) showToast('Обновлений нет')
    return false
  }

  const alreadyAnnounced = updaterVersion.value === release.latest_version
  updaterVersion.value = release.latest_version
  updaterNotes.value = release.notes || ''
  updaterManualUrl.value = release.release_url
  announceUpdate(release)
  if (!alreadyAnnounced) showToast(`Найдена версия ${release.latest_version}`)
  return true
}

async function checkLauncherUpdates(showToastOnNoUpdate = true) {
  if (!inDesktopTauri()) {
    if (showToastOnNoUpdate) showToast('Проверка обновлений доступна только в desktop launcher')
    return false
  }
  if (updaterBusy.value) return false
  updaterBusy.value = true
  updaterProgressDownloaded.value = 0
  updaterProgressTotal.value = 0
  try {
    return await checkRemoteReleaseFallback(showToastOnNoUpdate)
  } catch (error) {
    const message = `Не удалось проверить релиз: ${errorMessage(error)}`
    updaterStatus.value = message
    if (showToastOnNoUpdate) showToast(message)
    return false
  } finally {
    updaterBusy.value = false
  }
}

async function installLauncherUpdate() {
  if (!pendingUpdate) {
    if (updaterManualUrl.value) {
      if (!(await confirmDialog(`Открыть страницу загрузки версии ${updaterVersion.value || 'новее текущей'}?`, {
        title: 'Самообновление Nivora Launcher',
        detail: 'Для этой сборки нет автоматического пакета с контрольной суммой — установщик лежит на странице релизов GitHub.',
        confirmLabel: 'Открыть страницу',
      }))) return
      try {
        await bridge.openExternal(updaterManualUrl.value)
      } catch (error) {
        showToast(errorMessage(error), 'danger')
      }
      return
    }
    const found = await checkLauncherUpdates(false)
    if (!found || !pendingUpdate) return
  }
  const update = pendingUpdate
  if (!(await confirmDialog(`Установить обновление ${update.version}?`, {
    title: 'Самообновление Nivora Launcher',
    detail: 'Лаунчер скачает пакет обновления, проверит его по контрольной сумме sha256 и установит. На Linux система запросит пароль администратора.',
    confirmLabel: 'Установить',
  }))) return
  updaterBusy.value = true
  updaterStatus.value = update.quitAfter
    ? 'Скачиваю установщик обновления…'
    : `Загружаю пакет обновления ${update.version}…`
  updaterProgressDownloaded.value = 0
  updaterProgressTotal.value = 0
  try {
    await bridge.installRemoteRelease({ url: update.url, sha256: update.sha256, version: update.version })
    pendingUpdate = null
    updaterStatus.value = 'Обновление установлено. Перезапускаю лаунчер…'
    showToast('Обновление установлено, перезапуск…')
    await relaunch()
  } catch (error) {
    const message = errorMessage(error)
    if (update.quitAfter && !/[а-яё]/i.test(message)) {
      updaterStatus.value = 'Установщик запущен в тихом режиме, лаунчер закроется.'
      showToast('Установка запущена')
      return
    }
    updaterStatus.value = message
    showToast(message, 'danger')
  } finally {
    updaterBusy.value = false
  }
}

  return { inDesktopTauri, checkLauncherUpdates, installLauncherUpdate }
}
