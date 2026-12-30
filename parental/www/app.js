'use strict';

let plugin = null;
let status = {};
let config = {};
let apps = [];
let usage = { apps: [], totalMs: 0, totalMinutes: 0 };
let editingBlocked = new Set();
let editingLimits = {};
let lastLocation = null;

const $ = id => document.getElementById(id);
const sleep = ms => new Promise(r => setTimeout(r, ms));

function esc(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}

let toastTimer = null;
function toast(msg, isErr) {
  const el = $('toast');
  if (!el) return;
  el.textContent = msg;
  el.className = 'toast' + (isErr ? ' err' : '');
  el.classList.remove('hidden');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.add('hidden'), 3200);
}

async function waitPlugin() {
  for (let i = 0; i < 70; i++) {
    if (window.Capacitor && window.Capacitor.Plugins && window.Capacitor.Plugins.Parental) {
      return window.Capacitor.Plugins.Parental;
    }
    await sleep(100);
  }
  return null;
}

async function call(method, data) {
  if (!plugin) throw new Error('Нативный мост Райи недоступен');
  try {
    return await plugin[method](data || {});
  } catch (e) {
    const msg = (e && (e.message || e.errorMessage || e.error)) || String(e);
    throw new Error(msg);
  }
}

function row(cls, label, state) {
  const mark = cls === 'ok' ? '✓' : cls === 'warn' ? '!' : '✕';
  return `<div class="check-row ${cls}"><span class="mark">${mark}</span><span class="label">${esc(label)}</span><span class="state">${esc(state)}</span></div>`;
}

function renderHeader() {
  const active = !!status.protectionEnabled;
  const full = active && status.adminActive && status.accessibilityEnabled;
  const dot = $('statusDot');
  dot.className = 'dot' + (full ? '' : (active || status.adminActive ? ' warn' : ' err'));
  $('statusLine').textContent = full ? 'ЗАЩИТА АКТИВНА' : (active || status.adminActive ? 'ЧАСТИЧНО НАСТРОЕНО' : 'ЗАЩИТА ВЫКЛЮЧЕНА');

  let line;
  if (!active) line = 'Защита выключена. Включи «Щит» — и я возьму устройство под наблюдение.';
  else if (!status.adminActive) line = 'Включи права администратора: без них я не смогу защитить приложение от удаления и блокировать экран.';
  else if (!status.accessibilityEnabled) line = 'Активируй специальные возможности, чтобы я могла ограничивать приложения, время и контент.';
  else if (!status.deviceOwner) line = 'Базовый щит активен. Для максимальной неудаляемости назначь меня Device Owner — инструкция во вкладке «ЗАЩИТА».';
  else line = 'Все слои защиты активны. Устройство под полным контролем Райи. 😏';
  $('rayaLine').textContent = line;
}

function renderShield() {
  const usedMin = Math.round((status.todayUsageMs || 0) / 60000);
  const limit = Number(config.dailyLimitMinutes || 0);
  const screenOn = config.screenTimeEnabled !== false;
  $('todayMinutes').textContent = String(usedMin);
  $('todayLimit').textContent = (screenOn && limit > 0) ? ` / ${limit} мин` : ' · без лимита';
  const bar = $('todayBar');
  let pct = 0;
  if (screenOn && limit > 0) pct = Math.min(100, Math.round(usedMin / limit * 100));
  bar.style.width = pct + '%';
  bar.className = 'progress-fill' + (pct >= 100 ? ' bad' : pct >= 80 ? ' warn' : '');
  let hint = 'Служба статистики ещё не разрешена — открой вкладку «ЗАЩИТА» и включи доступ.';
  if (!status.usageAccess) hint = 'Нет доступа к статистике использования. Разреши его во вкладке «ЗАЩИТА».';
  else if (!screenOn || limit <= 0) hint = 'Дневной лимит не ограничен. Настроить можно во вкладке «ЭКРАН».';
  else if (pct >= 100) hint = 'Лимит исчерпан — Райя закрывает приложения экраном защиты.';
  else if (pct >= 80) hint = 'Израсходовано ' + pct + '% дневного лимита. Осталось ' + Math.max(0, limit - usedMin) + ' мин.';
  else hint = 'Израсходовано ' + pct + '% дневного лимита. Осталось ' + Math.max(0, limit - usedMin) + ' мин.';
  $('todayHint').textContent = hint;

  const rows = [];
  rows.push(row(status.adminActive ? 'ok' : 'bad', 'Права администратора устройства', status.adminActive ? 'АКТИВНЫ' : 'НЕ АКТИВНЫ'));
  rows.push(row(status.deviceOwner ? 'ok' : 'warn', 'Device Owner (защита от удаления)', status.deviceOwner ? 'ПОЛНЫЙ ДОСТУП' : 'НЕ НАЗНАЧЕН'));
  rows.push(row(status.accessibilityEnabled ? 'ok' : 'bad', 'Служба Райи (спец. возможности)', status.accessibilityEnabled ? 'РАБОТАЕТ' : 'ВЫКЛЮЧЕНА'));
  rows.push(row(status.serviceRunning ? 'ok' : 'warn', 'Постоянная служба защиты', status.serviceRunning ? 'ЗАПУЩЕНА' : 'ОСТАНОВЛЕНА'));
  rows.push(row(status.usageAccess ? 'ok' : 'warn', 'Доступ к статистике экрана', status.usageAccess ? 'РАЗРЕШЁН' : 'НЕТ ДОСТУПА'));
  $('shieldChecks').innerHTML = rows.join('');
}

function renderProtection() {
  const protectRows = [];
  protectRows.push(row(status.protectionEnabled ? 'ok' : 'bad', 'Общая защита Райи', status.protectionEnabled ? 'ВКЛЮЧЕНА' : 'ВЫКЛЮЧЕНА'));
  protectRows.push(row(status.adminActive ? 'ok' : 'bad', 'Администратор устройства', status.adminActive ? 'АКТИВЕН' : 'НЕ АКТИВЕН'));
  protectRows.push(row(status.deviceOwner ? 'ok' : 'warn', 'Владелец устройства (Device Owner)', status.deviceOwner ? 'ДА' : 'НЕТ'));
  protectRows.push(row(status.accessibilityEnabled ? 'ok' : 'bad', 'Специальные возможности', status.accessibilityEnabled ? 'ВКЛ' : 'ВЫКЛ'));
  protectRows.push(row(status.serviceRunning ? 'ok' : 'warn', 'Служба защиты', status.serviceRunning ? 'РАБОТАЕТ' : 'СТОИТ'));
  $('protectStatus').innerHTML = protectRows.join('');

  const accRows = [];
  accRows.push(row(status.accessibilityEnabled ? 'ok' : 'bad', 'Служба Райи в спец. возможностях', status.accessibilityEnabled ? 'ВКЛЮЧЕНА' : 'ВЫКЛЮЧЕНА'));
  accRows.push(row(status.usageAccess ? 'ok' : 'bad', 'Статистика использования', status.usageAccess ? 'РАЗРЕШЕНА' : 'ЗАПРЕЩЕНА'));
  accRows.push(row(status.overlayAllowed ? 'ok' : 'warn', 'Поверх других окон', status.overlayAllowed ? 'РАЗРЕШЕНО' : 'НЕ РАЗРЕШЕНО'));
  accRows.push(row(status.notificationsAllowed ? 'ok' : 'warn', 'Уведомления', status.notificationsAllowed ? 'РАЗРЕШЕНЫ' : 'НЕ РАЗРЕШЕНЫ'));
  accRows.push(row(status.batteryUnrestricted ? 'ok' : 'warn', 'Работа в фоне без ограничений', status.batteryUnrestricted ? 'ДА' : 'НЕТ'));
  $('accessChecks').innerHTML = accRows.join('');

  $('protectBtn').textContent = status.protectionEnabled ? '■ ОСТАНОВИТЬ ЗАЩИТУ' : '▶ ВКЛЮЧИТЬ ЗАЩИТУ';
  $('protectBtn').className = 'btn ' + (status.protectionEnabled ? 'danger' : 'primary');
  $('ownerCmd').textContent = status.deviceOwnerCommand || 'adb shell dpm set-device-owner ru.enterprise3826.parental/.RayaDeviceAdminReceiver';
  $('pkgName').textContent = status.packageName || 'ru.enterprise3826.parental';
  $('ownerHint').textContent = status.deviceOwner
    ? '✓ Приложение является владельцем устройства. Удаление и отключение администратора заблокированы системой.'
    : 'Статус: Device Owner не назначен. На ПК с Android SDK выполните команду выше при подключённом по USB устройстве (включаются «Для разработчиков» и «Отладка по USB»).';
  $('blockUninstallBtn').disabled = !status.deviceOwner;
  $('strictGuard').checked = config.strictUninstallGuard !== false;
}

function renderUsageList() {
  const list = $('usageList');
  const items = (usage && usage.apps) || [];
  if (!items.length) {
    list.innerHTML = '<div class="hint">Нет данных за сегодня. Разреши «Доступ к статистике использования» во вкладке ЗАЩИТА, затем обнови.</div>';
    return;
  }
  const maxMs = Math.max(1, ...items.map(a => a.ms || 0));
  list.innerHTML = items.slice(0, 25).map(a => {
    const pct = Math.min(100, Math.round((a.ms || 0) / maxMs * 100));
    const mins = Math.max(1, Math.round((a.ms || 0) / 60000));
    return `<div class="usage-item">
      <div class="top"><span>${esc(a.name || a.package)}</span><span>${mins} мин</span></div>
      <div class="bar"><i style="width:${pct}%"></i></div>
      <div class="pkg">${esc(a.package || '')}</div>
    </div>`;
  }).join('');
}

function syncScreenForm() {
  $('screenTimeEnabled').checked = config.screenTimeEnabled !== false;
  $('dailyLimit').value = config.dailyLimitMinutes != null ? config.dailyLimitMinutes : 120;
  $('bedtimeEnabled').checked = !!config.bedtimeEnabled;
  $('bedtimeStart').value = config.bedtimeStart || '21:00';
  $('bedtimeEnd').value = config.bedtimeEnd || '07:00';
  $('filterEnabled').checked = !!config.filterEnabled;
  $('filterKeywords').value = config.filterKeywords || '';
  $('strictGuard').checked = config.strictUninstallGuard !== false;
}

function syncRulesFromConfig() {
  editingBlocked = new Set(Array.isArray(config.blockedApps) ? config.blockedApps : []);
  editingLimits = {};
  if (config.appLimits && typeof config.appLimits === 'object') {
    for (const k of Object.keys(config.appLimits)) {
      const v = Number(config.appLimits[k] || 0);
      if (v > 0) editingLimits[k] = v;
    }
  }
}

function renderAppList() {
  const q = ($('appSearch').value || '').trim().toLowerCase();
  const filtered = apps.filter(a => !q || (a.name || '').toLowerCase().includes(q) || (a.package || '').toLowerCase().includes(q));
  const list = $('appList');
  $('appsSummary').textContent = `Всего: ${apps.length} · показано: ${filtered.length} · заблокировано: ${editingBlocked.size} · с лимитом: ${Object.keys(editingLimits).length}`;
  if (!filtered.length) {
    list.innerHTML = '<div class="hint">Приложения не найдены.</div>';
    return;
  }
  list.innerHTML = filtered.map(a => {
    const pkg = esc(a.package);
    const checked = editingBlocked.has(a.package) ? ' checked' : '';
    const lim = editingLimits[a.package] ? esc(editingLimits[a.package]) : '';
    const letter = esc((a.name || a.package || '?').trim().charAt(0).toUpperCase() || '?');
    return `<div class="app-row" data-pkg="${pkg}">
      <div class="app-icon">${letter}</div>
      <div class="app-meta">
        <div class="app-name">${esc(a.name || a.package)}${a.system ? ' <span style="color:var(--dim);font-weight:400">· сист.</span>' : ''}</div>
        <div class="app-pkg">${pkg}</div>
      </div>
      <label class="app-block"><input type="checkbox" class="app-block-cb" data-pkg="${pkg}"${checked}>Блок</label>
      <input type="number" class="app-limit" data-pkg="${pkg}" min="0" max="1440" step="5" placeholder="мин" value="${lim}" inputmode="numeric">
    </div>`;
  }).join('');
  list.querySelectorAll('.app-block-cb').forEach(cb => {
    cb.addEventListener('change', () => {
      const pkg = cb.getAttribute('data-pkg');
      if (cb.checked) editingBlocked.add(pkg); else editingBlocked.delete(pkg);
      renderAppList();
    });
  });
  list.querySelectorAll('.app-limit').forEach(inp => {
    inp.addEventListener('change', () => {
      const pkg = inp.getAttribute('data-pkg');
      const val = Math.max(0, Math.min(1440, parseInt(inp.value || '0', 10) || 0));
      inp.value = val > 0 ? String(val) : '';
      if (val > 0) editingLimits[pkg] = val; else delete editingLimits[pkg];
      $('appsSummary').textContent = `Всего: ${apps.length} · показано: ${filtered.length} · заблокировано: ${editingBlocked.size} · с лимитом: ${Object.keys(editingLimits).length}`;
    });
  });
}

async function refreshStatus() {
  status = await call('getStatus');
  renderHeader();
  renderShield();
  renderProtection();
}

async function refreshConfig() {
  config = await call('getConfig');
  syncScreenForm();
  syncRulesFromConfig();
  renderShield();
  renderProtection();
}

async function refreshUsage() {
  try {
    const startOfDay = new Date(); startOfDay.setHours(0, 0, 0, 0);
    usage = await call('getUsageStats', { start: startOfDay.getTime(), end: Date.now() });
    renderUsageList();
  } catch (e) {
    usage = { apps: [], totalMs: 0, totalMinutes: 0 };
    renderUsageList();
  }
}

async function refreshApps() {
  try {
    const res = await call('getInstalledApps');
    apps = (res && res.apps) || [];
    renderAppList();
  } catch (e) {
    $('appsSummary').textContent = 'Не удалось получить список: ' + e.message;
  }
}

function fmtTime(ms) {
  if (!ms) return '—';
  const d = new Date(ms);
  const p = n => String(n).padStart(2, '0');
  return `${p(d.getDate())}.${p(d.getMonth() + 1)}.${d.getFullYear()} ${p(d.getHours())}:${p(d.getMinutes())}`;
}

function showLocation(loc) {
  const info = $('locInfo');
  const link = $('mapLink');
  if (!loc || !loc.available) {
    info.textContent = 'Последние координаты появятся после запроса геолокации.';
    link.style.display = 'none';
    return;
  }
  lastLocation = loc;
  info.innerHTML = `Широта: <b>${Number(loc.lat).toFixed(6)}</b> · Долгота: <b>${Number(loc.lon).toFixed(6)}</b><br>Обновлено: ${esc(fmtTime(loc.time))}`;
  link.href = `https://maps.google.com/?q=${encodeURIComponent(loc.lat + ',' + loc.lon)}`;
  link.style.display = 'inline-flex';
}

async function refreshLastLocation() {
  try {
    const loc = await call('getLastLocation');
    showLocation(loc);
  } catch (e) {
    showLocation(null);
  }
}

async function refreshLive() {
  try {
    status = await call('getStatus');
    renderHeader();
    renderShield();
    renderProtection();
    await refreshUsage();
  } catch (e) { /* тихо */ }
}

async function refreshAll() {
  try {
    await refreshStatus();
    await refreshConfig();
    await Promise.allSettled([refreshUsage(), refreshApps(), refreshLastLocation()]);
    renderAppList();
  } catch (e) {
    toast('Ошибка обновления: ' + e.message, true);
  }
}

async function enterApp() {
  $('pinGate').classList.add('hidden');
  $('app').classList.remove('hidden');
  await refreshAll();
}

function switchTab(idx) {
  document.querySelectorAll('nav button').forEach(b => b.classList.toggle('active', b.getAttribute('data-tab') === String(idx)));
  document.querySelectorAll('.tab').forEach(t => t.classList.toggle('active', t.id === 'tab' + idx));
  const content = document.querySelector('.content');
  if (content) content.scrollTop = 0;
}

async function handleCreatePin() {
  const p1 = ($('newPin').value || '').trim();
  const p2 = ($('newPin2').value || '').trim();
  const err = $('pinErr');
  err.textContent = '';
  if (!/^\d{4,8}$/.test(p1)) { err.textContent = 'PIN должен состоять из 4–8 цифр.'; return; }
  if (p1 !== p2) { err.textContent = 'PIN-коды не совпадают.'; return; }
  try {
    await call('setPin', { pin: p1 });
    await call('verifyPin', { pin: p1 });
    toast('PIN родителя создан');
    await enterApp();
  } catch (e) {
    err.textContent = e.message;
  }
}

async function handleLoginPin() {
  const pin = ($('pinInput').value || '').trim();
  const err = $('pinErr2');
  err.textContent = '';
  if (!pin) { err.textContent = 'Введите PIN.'; return; }
  try {
    const res = await call('verifyPin', { pin });
    if (res && res.ok) {
      $('pinInput').value = '';
      await enterApp();
    } else {
      err.textContent = 'Неверный PIN. Попробуйте ещё раз.';
    }
  } catch (e) {
    err.textContent = e.message;
  }
}

async function saveScreenRules() {
  try {
    const payload = {
      dailyLimitMinutes: Math.max(0, Math.min(1440, parseInt($('dailyLimit').value || '0', 10) || 0)),
      screenTimeEnabled: $('screenTimeEnabled').checked,
      bedtimeEnabled: $('bedtimeEnabled').checked,
      bedtimeStart: $('bedtimeStart').value || '21:00',
      bedtimeEnd: $('bedtimeEnd').value || '07:00',
      filterEnabled: $('filterEnabled').checked,
      filterKeywords: $('filterKeywords').value.trim()
    };
    config = await call('saveRules', payload);
    syncScreenForm();
    renderShield();
    toast('Правила экрана сохранены');
  } catch (e) {
    toast('Не удалось сохранить: ' + e.message, true);
  }
}

async function saveAppRules() {
  try {
    const appLimits = {};
    for (const k of Object.keys(editingLimits)) {
      const v = Number(editingLimits[k] || 0);
      if (v > 0) appLimits[k] = Math.round(v);
    }
    const payload = {
      blockedApps: Array.from(editingBlocked),
      appLimits: appLimits
    };
    config = await call('saveRules', payload);
    syncRulesFromConfig();
    renderAppList();
    toast('Правила приложений сохранены');
  } catch (e) {
    toast('Не удалось сохранить: ' + e.message, true);
  }
}

async function saveGuardSettings() {
  try {
    config = await call('saveRules', { strictUninstallGuard: $('strictGuard').checked });
    syncScreenForm();
    toast('Настройки антиудаления сохранены');
  } catch (e) {
    toast('Не удалось сохранить: ' + e.message, true);
  }
}

async function changePin() {
  const oldPin = ($('oldPin').value || '').trim();
  const p1 = ($('changePin1').value || '').trim();
  const p2 = ($('changePin2').value || '').trim();
  if (!/^\d{4,8}$/.test(p1)) { toast('Новый PIN — 4–8 цифр', true); return; }
  if (p1 !== p2) { toast('Новые PIN-коды не совпадают', true); return; }
  try {
    await call('setPin', { pin: p1, oldPin: oldPin });
    $('oldPin').value = $('changePin1').value = $('changePin2').value = '';
    toast('PIN родителя изменён');
  } catch (e) {
    toast(e.message, true);
  }
}

function bindEvents() {
  $('createPinBtn').addEventListener('click', handleCreatePin);
  $('loginPinBtn').addEventListener('click', handleLoginPin);
  $('pinInput').addEventListener('keydown', e => { if (e.key === 'Enter') handleLoginPin(); });
  $('newPin2').addEventListener('keydown', e => { if (e.key === 'Enter') handleCreatePin(); });

  document.querySelectorAll('nav button').forEach(b => {
    b.addEventListener('click', () => switchTab(Number(b.getAttribute('data-tab'))));
  });
  $('gotoScreen').addEventListener('click', () => switchTab(1));
  $('gotoApps').addEventListener('click', () => switchTab(2));
  $('gotoProtect').addEventListener('click', () => switchTab(3));

  $('refreshBtn').addEventListener('click', async () => {
    await refreshAll();
    toast('Данные обновлены');
  });
  $('lockBtn').addEventListener('click', async () => {
    try {
      await call('lockNow');
    } catch (e) {
      toast(e.message, true);
    }
  });

  $('saveScreenBtn').addEventListener('click', saveScreenRules);
  $('saveAppsBtn').addEventListener('click', saveAppRules);
  $('saveGuardBtn').addEventListener('click', saveGuardSettings);
  $('changePinBtn').addEventListener('click', changePin);

  $('refreshAppsBtn').addEventListener('click', refreshApps);
  $('appSearch').addEventListener('input', renderAppList);

  $('limitPresets').querySelectorAll('button').forEach(b => {
    b.addEventListener('click', () => { $('dailyLimit').value = b.getAttribute('data-limit'); });
  });
  $('bedPresets').querySelectorAll('button').forEach(b => {
    b.addEventListener('click', () => {
      $('bedtimeStart').value = b.getAttribute('data-start');
      $('bedtimeEnd').value = b.getAttribute('data-end');
      $('bedtimeEnabled').checked = true;
    });
  });

  $('protectBtn').addEventListener('click', async () => {
    try {
      status = await call('setProtection', { enabled: !status.protectionEnabled });
      renderHeader(); renderShield(); renderProtection();
      toast(status.protectionEnabled ? 'Защита Райи включена' : 'Защита Райи остановлена');
    } catch (e) { toast(e.message, true); }
  });

  $('adminBtn').addEventListener('click', async () => {
    try {
      await call('requestAdmin');
      toast('Подтвердите назначение прав администратора на экране Android');
    } catch (e) { toast(e.message, true); }
  });

  $('accessBtn').addEventListener('click', async () => {
    try { await call('openAccessibilitySettings'); } catch (e) { toast(e.message, true); }
  });
  $('usageBtn').addEventListener('click', async () => {
    try { await call('openUsageAccessSettings'); } catch (e) { toast(e.message, true); }
  });
  $('overlayBtn').addEventListener('click', async () => {
    try { await call('openOverlaySettings'); } catch (e) { toast(e.message, true); }
  });
  $('notifBtn').addEventListener('click', async () => {
    try {
      if (!status.notificationsAllowed) await call('requestRuntimePermissions');
      else await call('openNotificationSettings');
    } catch (e) { toast(e.message, true); }
  });
  $('batteryBtn').addEventListener('click', async () => {
    try { await call('openBatterySettings'); } catch (e) { toast(e.message, true); }
  });
  $('permBtn').addEventListener('click', async () => {
    try {
      await call('requestRuntimePermissions');
      toast('Разрешите геолокацию и уведомления в появившемся окне');
    } catch (e) { toast(e.message, true); }
  });

  $('locBtn').addEventListener('click', async () => {
    try {
      const loc = await call('getLocation');
      showLocation({ available: true, lat: loc.lat, lon: loc.lon, time: loc.time });
      toast('Координаты получены');
    } catch (e) {
      toast(e.message, true);
    }
  });

  $('copyCmdBtn').addEventListener('click', async () => {
    const text = $('ownerCmd').textContent;
    try {
      await navigator.clipboard.writeText(text);
      toast('Команда скопирована');
    } catch (e) {
      toast('Не удалось скопировать: ' + e.message, true);
    }
  });

  $('blockUninstallBtn').addEventListener('click', async () => {
    try {
      await call('setUninstallBlocked', { enabled: true });
      toast('Удаление приложения заблокировано системой');
      await refreshStatus();
    } catch (e) {
      toast(e.message, true);
    }
  });

  document.addEventListener('visibilitychange', () => {
    if (!document.hidden && !$('app').classList.contains('hidden')) {
      refreshAll();
    }
  });
}

async function init() {
  bindEvents();
  plugin = await waitPlugin();
  if (!plugin) {
    $('pinSetup').classList.remove('hidden');
    $('pinErr').textContent = 'Нативный мост Райи не найден. Пересоберите APK.';
    $('createPinBtn').disabled = true;
    return;
  }
  try {
    status = await call('getStatus');
  } catch (e) {
    toast('Ошибка запуска: ' + e.message, true);
    return;
  }
  if (status.pinSet) {
    $('pinSetup').classList.add('hidden');
    $('pinLogin').classList.remove('hidden');
    $('pinInput').focus();
  } else {
    $('pinSetup').classList.remove('hidden');
    $('pinLogin').classList.add('hidden');
    $('newPin').focus();
  }
  setInterval(() => {
    if (!document.hidden && !$('app').classList.contains('hidden')) refreshLive();
  }, 15000);
}

window.addEventListener('DOMContentLoaded', init);
