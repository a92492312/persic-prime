
/* ================== UI ПРИЛОЖЕНИЯ ================== */

function applyConfigToUI() {
  if (!cfg) return;
  $('connMode').value = cfg.connMode;
  $('pcUrl').value = cfg.pcUrl;
  $('pcPin').value = cfg.pcPin;
  $('workerUrl').value = cfg.workerUrl;
  const modelSel = $('modelName');
  modelSel.value = cfg.modelName || 'gemini-3.5-flash-lite';
  if (!modelSel.value) modelSel.value = 'opencode/deepseek-v4.1-flash-free';
  $('apiKeys').value = cfg.apiKeys;
  $('soulText').value = cfg.soul;
  $('dossierList').textContent = cfg.dossier;
}

function setStatus(text, kind) {
  $('statusLine').textContent = text;
  const d = $('statusDot');
  d.className = 'dot' + (kind ? ' ' + kind : '');
}

function showToast(text, warn) {
  const t = $('toast');
  t.textContent = text;
  t.classList.toggle('warn', !!warn);
  t.classList.add('show');
  clearTimeout(showToast._tid);
  showToast._tid = setTimeout(() => t.classList.remove('show'), 2400);
}

function updateConnectionUI() {
  const state = $('connState');
  const hint = $('connHint');
  if (state) {
    state.textContent = serverAvailable ? 'ОНЛАЙН' : 'НЕДОСТУПЕН';
    state.className = 'conn-state ' + (serverAvailable ? 'ok' : 'err');
  }
  if (hint) hint.textContent = (serverAvailable ? 'Подключено: ' : 'Сервер: ') + getServerBase();
}

async function testConnection() {
  if (!cfg) return false;
  saveLocalConfig(true);
  setStatus('ПРОВЕРКА СВЯЗИ...', 'warn');
  updateConnectionUI();
  const btn = $('testConnBtn');
  if (btn) { btn.disabled = true; btn.textContent = '⏳ ПРОВЕРЯЮ КАНАЛ...'; }
  let ok = false;
  try {
    ok = await checkServer();
    if (ok) {
      cfg.pcUrl = getServerBase();
      $('pcUrl').value = cfg.pcUrl;
      setStatus('СВЯЗЬ С ПК УСТАНОВЛЕНА');
      addMsg('sys', 'Диагностика', '✔ Канал с ядром ПК активен: ' + cfg.pcUrl);
      showToast('Связь с ПК установлена');
      if (authToken) scheduleServerSync();
    } else {
      setStatus('ПК НЕДОСТУПЕН', 'err');
      addMsg('sys', 'Диагностика', '⚠ Не удалось связаться с сервером. Проверь Wi‑Fi и адрес в поле «Мост к ядру ПК». Доступные попытки: ' + serverCandidates().join(', '));
      showToast('ПК недоступен', true);
    }
  } finally {
    if (btn) { btn.disabled = false; btn.textContent = '⚡ ПРОВЕРИТЬ СВЯЗЬ'; }
    updateConnectionUI();
  }
  return ok;
}

function updateModeUI() {
  if (!cfg) return;
  cfg.connMode = $('connMode').value;
  const badge = $('modeToggle');
  badge.textContent = MODE_LABELS[cfg.connMode][0];
  badge.classList.toggle('pc', cfg.connMode === 'pc');
  document.querySelectorAll('#modeSeg button').forEach(b => {
    b.classList.toggle('active', b.dataset.mode === cfg.connMode);
  });
  saveLocalConfig(true);
}

function setMode(mode) {
  $('connMode').value = mode;
  updateModeUI();
  showToast('Режим: ' + MODE_LABELS[mode][1]);
}

function toggleMode() {
  const order = ['hybrid', 'pc', 'auto'];
  const next = order[(order.indexOf(cfg.connMode) + 1) % order.length];
  setMode(next);
}

function saveLocalConfig(silent) {
  if (!cfg) return;
  cfg.connMode = $('connMode').value;
  cfg.pcUrl = normalizeServerUrl($('pcUrl').value);
  if (isUsableServerUrl(cfg.pcUrl)) setServerBase(cfg.pcUrl);
  else cfg.pcUrl = getServerBase();
  cfg.pcPin = $('pcPin').value.trim();
  cfg.workerUrl = $('workerUrl').value.trim().replace(/\/+$/, '');
  cfg.modelName = $('modelName').value;
  const modelOpt = $('modelName').selectedOptions && $('modelName').selectedOptions[0];
  cfg.provider = (modelOpt && modelOpt.dataset.provider) || 'gemini';
  cfg.apiKeys = $('apiKeys').value.trim();
  cfg.soul = $('soulText').value.trim();
  // сохраняем выбранную автоблокировку, если поле уже доступно
  if ($('lockSelect') && $('lockSelect').options.length) cfg.lockMinutes = Number($('lockSelect').value);
  saveUserData();
  updateConnectionUI();
  if (!silent) {
    const box = document.createElement('div');
    box.className = 'msg sys';
    box.innerHTML = '<div class="msg-head"><span>Система</span><span class="msg-time">' + nowTime() + '</span></div>✔ Настройки и матрица личности сохранены в аккаунте.';
    $('tab0').appendChild(box);
    $('tab0').scrollTop = $('tab0').scrollHeight;
    showToast('Настройки сохранены');
  }
}

function nowTime() {
  return new Date().toLocaleTimeString('ru-RU', { hour: '2-digit', minute: '2-digit' });
}

function escapeHtml(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

function formatText(text) {
  let html = escapeHtml(text);
  html = html.replace(/```([\s\S]*?)```/g, (_, code) => '<code style="display:block;white-space:pre-wrap;padding:8px;margin:6px 0;border-radius:8px">' + code + '</code>');
  html = html.replace(/`([^`\n]+)`/g, '<code>$1</code>');
  html = html.replace(/\*\*([^*\n]+)\*\*/g, '<b>$1</b>');
  html = html.replace(/(https?:\/\/[^\s<]+)/g, '<a href="$1" target="_blank" rel="noopener">$1</a>');
  return html;
}

function addMsg(cls, author, text) {
  const box = $('tab0');
  const div = document.createElement('div');
  div.className = 'msg ' + cls;
  const head = document.createElement('div');
  head.className = 'msg-head';
  head.innerHTML = '<span>' + escapeHtml(author) + '</span><span class="msg-time">' + nowTime() + '</span>';
  const body = document.createElement('div');
  body.innerHTML = formatText(text);
  div.appendChild(head);
  div.appendChild(body);
  box.appendChild(div);
  box.scrollTop = box.scrollHeight;
  return div;
}

function addTyping() {
  const box = $('tab0');
  const div = document.createElement('div');
  div.className = 'msg raya';
  div.innerHTML = '<div class="msg-head"><span>Райя Абер</span><span class="msg-time">' + nowTime() + '</span></div><div class="typing"><i></i><i></i><i></i></div>';
  box.appendChild(div);
  box.scrollTop = box.scrollHeight;
  return div;
}

function switchTab(idx) {
  document.querySelectorAll('main').forEach((m, i) => m.classList.toggle('active', i === idx));
  document.querySelectorAll('nav button').forEach(b => b.classList.toggle('active', Number(b.dataset.tab) === idx));
  $('chatBar').classList.toggle('hidden', idx !== 0);
}

function initChat() {
  const box = $('tab0');
  box.innerHTML = '';
  addMsg('raya', 'Райя Абер', 'Мобильный терминал П.Е.Р.С.И.К. ПРАЙМ активирован. Я на связи — как через ядро твоего ПК, так и автономно.');
  const chips = document.createElement('div');
  chips.className = 'chips';
  [['Статус системы', 'Доложи статус системы'], ['Что в памяти?', 'Что сейчас в твоей памяти?'], ['Идея для проекта', 'Предложи идею для проекта raya_prime_dev']].forEach(([label, text]) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'chip';
    b.textContent = label;
    b.onclick = () => { $('msgInput').value = text; sendMsg(); };
    chips.appendChild(b);
  });
  box.appendChild(chips);
  box.scrollTop = 0;
}

/* ================== СЕТЬ И РАЙЯ ================== */

async function syncWithPC() {
  saveLocalConfig(true);
  setStatus('СИНХРОНИЗАЦИЯ С ПК...', 'warn');
  const ctrl = new AbortController();
  const tid = setTimeout(() => ctrl.abort(), 15000);
  try {
    const r = await fetch(getServerBase() + '/api/sync', { headers: { 'X-Raya-Pin': cfg.pcPin }, cache: 'no-store', signal: ctrl.signal });
    if (!r.ok) throw new Error('HTTP ' + r.status + ' (проверь PIN-код)');
    const data = await r.json();
    if (data.soul) { cfg.soul = data.soul; $('soulText').value = data.soul; }
    if (data.dossier) { cfg.dossier = data.dossier; $('dossierList').textContent = data.dossier; }
    if (data.keys && data.keys.length) {
      cfg.apiKeys = data.keys.join('\n');
      $('apiKeys').value = cfg.apiKeys;
    }
    saveUserData();
    serverAvailable = true;
    updateConnectionUI();
    setStatus('ЯДРО ПК: СИНХРОНИЗИРОВАНО');
    addMsg('sys', 'Синхронизация', '✔ Матрица личности, досье и ключи (' + (data.keys ? data.keys.length : 0) + ' шт.) перенесены с ПК на телефон.');
    showToast('Синхронизировано с ПК');
  } catch (e) {
    serverAvailable = false;
    updateConnectionUI();
    setStatus('ПК НЕДОСТУПЕН · АВТОНОМНО', 'warn');
    const reason = e && e.name === 'AbortError' ? 'таймаут соединения' : (e && e.message ? e.message : String(e));
    addMsg('sys', 'Ошибка моста ПК', '⚠ ' + reason + '. Проверь адрес сервера: ' + getServerBase());
    showToast('ПК недоступен', true);
  } finally {
    clearTimeout(tid);
  }
}

async function checkOTAUpdate() {
  if (IS_NATIVE) return;
  if (!cfg || !isUsableServerUrl(getServerBase())) return;
  if (document.body.classList.contains('locked')) return;
  try {
    const r = await fetch(getServerBase() + '/api/version?t=' + Date.now(), { cache: 'no-store' });
    if (!r.ok) return;
    const v = await r.json();
    if (!v.verified) return;
    const localTs = Number(localStorage.getItem('raya_mobile_build_ts') || '0');
    if (v.build_ts > localTs) {
      addMsg('sys', 'OTA-Обновление', `⏳ Обнаружена подтверждённая версия v${v.version} (${v.changelog}). Обновляю...`);
      localStorage.setItem('raya_mobile_build_ts', String(v.build_ts));
      localStorage.setItem('raya_mobile_ver', v.version);
      if ('serviceWorker' in navigator && navigator.serviceWorker.controller) {
        navigator.serviceWorker.controller.postMessage({ type: 'OTA_UPDATE', version: v.version });
        setTimeout(() => window.location.reload(), 1200);
      } else {
        window.location.reload();
      }
    }
  } catch (e) {}
}

let autonomousCtxSentAt = 0;
async function askAutonomous(question) {
  const keys = cfg.apiKeys.split('\n').map(k => k.trim()).filter(Boolean);
  if (!keys.length) throw new Error('Нет API-ключей. Введи ключ в 03 · СИСТЕМА или синхронизируйся с ПК.');
  const nowMs = Date.now();
  const fullContext = !autonomousCtxSentAt || (nowMs - autonomousCtxSentAt > 30 * 60 * 1000);
  autonomousCtxSentAt = nowMs;
  let lastErr = '';
  const workerBase = normalizeServerUrl(cfg.workerUrl);
  if (!/^https?:\/\//i.test(workerBase)) throw new Error('Не задан Worker URL в 03 · СИСТЕМА.');
  for (const key of keys) {
    const ctrl = new AbortController();
    const tid = setTimeout(() => ctrl.abort(), 90000);
    try {
      const url = `${workerBase}/v1beta/models/${cfg.modelName}:generateContent?key=${encodeURIComponent(key)}`;
      const r = await fetch(url, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        signal: ctrl.signal,
        body: JSON.stringify({
          systemInstruction: { parts: [{ text: fullContext
            ? String(cfg.soul || '').slice(0, 2500) + '\n\nПамять:\n' + String(cfg.dossier || '').slice(-6000)
            : String(cfg.soul || '').slice(0, 400) }] },
          contents: [{ role: 'user', parts: [{ text: String(question || '').slice(0, 2000) }] }]
        })
      });
      const d = await r.json().catch(() => ({}));
      if (r.ok && d.candidates && d.candidates[0]) {
        return d.candidates[0].content.parts.map(p => p.text).join('');
      }
      lastErr = (d.error && d.error.message) || r.status + ' ' + r.statusText || 'Ошибка API';
    } catch (e) {
      lastErr = e && e.name === 'AbortError' ? 'таймаут' : (e && e.message ? e.message : String(e));
    } finally {
      clearTimeout(tid);
    }
  }
  throw new Error('Автономный канал недоступен (' + lastErr + ').');
}

async function sendMsg() {
  if (!cfg) return;
  const inp = $('msgInput');
  const q = inp.value.trim();
  if (!q) return;
  inp.value = '';
  addMsg('user', 'Носитель', q);
  setStatus('РАЙЯ ДУМАЕТ...', 'warn');
  const typing = addTyping();

  try {
    let replyText = '';
    let sourceLabel = '';
    if (cfg.connMode === 'pc' || cfg.connMode === 'hybrid') {
      let pcErr = null;
      try {
        const ctrl = new AbortController();
        const tid = setTimeout(() => ctrl.abort(), 120000);
        let r;
        try {
          r = await fetch(getServerBase() + '/api/chat', {
            method: 'POST',
            signal: ctrl.signal,
            cache: 'no-store',
            headers: { 'Content-Type': 'application/json', 'X-Raya-Pin': cfg.pcPin },
            body: JSON.stringify({ question: q, model: cfg.modelName, provider: cfg.provider || '', source: 'mobile', sender: (currentUser && currentUser.name) || 'Носитель' })
          });
        } finally {
          clearTimeout(tid);
        }
        if (!r.ok) throw new Error('ПК HTTP ' + r.status);
        const d = await r.json();
        if (d.error) throw new Error(d.error);
        if (!d.answer) throw new Error('ядро вернуло пустой ответ');
        replyText = d.answer;
        sourceLabel = 'Райя [Ядро ПК]';
        serverAvailable = true;
        updateConnectionUI();
      } catch (e) {
        pcErr = e && e.name === 'AbortError' ? new Error('таймаут ядра ПК') : e;
        if (cfg.connMode === 'pc') throw pcErr;
        try {
          replyText = await askAutonomous(q);
          sourceLabel = 'Райя [Автономно · Worker]';
        } catch (autoErr) {
          throw new Error('ПК: ' + pcErr.message + '; автономно: ' + autoErr.message);
        }
      }
    } else {
      replyText = await askAutonomous(q);
      sourceLabel = 'Райя [Автономно · Worker]';
    }
    typing.remove();
    addMsg('raya', sourceLabel, replyText);
    setStatus(serverAvailable ? 'СВЯЗЬ СТАБИЛЬНА' : 'РАЙЯ НА СВЯЗИ');
    updateConnectionUI();
  } catch (e) {
    typing.remove();
    const msg = e && e.name === 'AbortError' ? 'таймаут соединения' : (e && e.message ? e.message : String(e));
    addMsg('sys', 'Сбой канала', '⚠ ' + msg + '\nПроверь адрес сервера в 03 · СИСТЕМА → «ПРОВЕРИТЬ СВЯЗЬ».');
    setStatus('ОШИБКА СВЯЗИ', 'err');
    updateConnectionUI();
    showToast('Ошибка связи', true);
  }
}
