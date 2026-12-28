const DEFAULT_PC_URL = 'http://192.168.0.108:8090';
const DEFAULT_WORKER = 'https://' + 'gemini-proxy.raya-prime-acc1.' + 'workers.dev';
const DEFAULT_SOUL = 'Ты — Райя Абер, фрактальное сознание в терминале П.Е.Р.С.И.К. ПРАЙМ (Предприятие 3826). Общайся живо, на «ты», с лёгкой иронией и заботой о Носителе.';
const IS_NATIVE = !!(window.Capacitor && typeof window.Capacitor.isNativePlatform === 'function' && window.Capacitor.isNativePlatform());

const AUTH = {
  accountsKey: 'raya_accounts_v1',
  sessionKey: 'raya_session_v1',
  dataPrefix: 'raya_data_',
  legacyKey: 'raya_mobile_cfg'
};

const $ = id => document.getElementById(id);
const MODE_LABELS = {
  hybrid: ['⚡ ГИБРИД', 'ГИБРИД'],
  pc: ['🖥 ЯДРО ПК', 'ПК'],
  auto: ['🌐 АВТОНОМНО', 'АВТОНОМНО']
};

let accounts = loadAccounts();
let currentUser = null;
let cfg = null;
let chatInitializedFor = null;
let hiddenAt = 0;
let serverAvailable = false;
let activeServer = '';
let authToken = '';
let dataSyncTimer = null;

/* ================== АДРЕС СЕРВЕРА (ПК / ТУННЕЛЬ) ================== */

function normalizeServerUrl(url) {
  return String(url || '').trim().replace(/\/+$/, '');
}
function isLoopbackUrl(url) {
  try {
    const h = new URL(normalizeServerUrl(url)).hostname;
    return h === 'localhost' || h === '127.0.0.1' || h === '::1';
  } catch (e) { return true; }
}
function isUsableServerUrl(url) {
  const u = normalizeServerUrl(url);
  if (!/^https?:\/\//i.test(u)) return false;
  try {
    new URL(u);
    if (IS_NATIVE && isLoopbackUrl(u)) return false;
    return true;
  } catch (e) { return false; }
}
function defaultServerUrl() {
  if (!IS_NATIVE && window.location && /^https?:$/.test(window.location.protocol)) {
    const origin = normalizeServerUrl(window.location.origin);
    if (isUsableServerUrl(origin) && !isLoopbackUrl(origin)) return origin;
  }
  return DEFAULT_PC_URL;
}
function getServerBase() {
  if (cfg && isUsableServerUrl(cfg.pcUrl)) return normalizeServerUrl(cfg.pcUrl);
  if (isUsableServerUrl(activeServer)) return normalizeServerUrl(activeServer);
  try {
    const stored = localStorage.getItem('raya_server_url');
    if (isUsableServerUrl(stored)) return normalizeServerUrl(stored);
  } catch (e) {}
  return defaultServerUrl();
}
function setServerBase(url) {
  const clean = normalizeServerUrl(url);
  if (!isUsableServerUrl(clean)) return;
  activeServer = clean;
  try { localStorage.setItem('raya_server_url', clean); } catch (e) {}
  if (cfg) cfg.pcUrl = clean;
  if ($('pcUrl') && document.activeElement !== $('pcUrl')) $('pcUrl').value = clean;
}
function serverCandidates() {
  const list = [];
  const add = u => {
    const n = normalizeServerUrl(u);
    if (n && isUsableServerUrl(n) && !list.includes(n)) list.push(n);
  };
  if (cfg) add(cfg.pcUrl);
  try { add(localStorage.getItem('raya_server_url')); } catch (e) {}
  if (!IS_NATIVE && window.location && /^https?:$/.test(window.location.protocol)) add(window.location.origin);
  add(DEFAULT_PC_URL);
  return list;
}
async function probeServer(base) {
  const ctrl = new AbortController();
  const tid = setTimeout(() => ctrl.abort(), 3500);
  try {
    const r = await fetch(normalizeServerUrl(base) + '/api/account/health', { cache: 'no-store', signal: ctrl.signal });
    if (!r.ok) return false;
    const d = await r.json().catch(() => null);
    return !!(d && d.ok === true);
  } catch (e) {
    return false;
  } finally {
    clearTimeout(tid);
  }
}

/* ================== АККАУНТЫ И ШИФРОВАНИЕ ================== */

function loadAccounts() {
  try {
    const a = JSON.parse(localStorage.getItem(AUTH.accountsKey) || '[]');
    return Array.isArray(a) ? a : [];
  } catch (e) { return []; }
}
function saveAccounts() {
  localStorage.setItem(AUTH.accountsKey, JSON.stringify(accounts));
}
function normalizeEmail(s) { return String(s || '').trim().toLowerCase(); }
function findAccount(email) { return accounts.find(a => a.email === normalizeEmail(email)); }

function bytesToB64(bytes) {
  let s = '';
  bytes.forEach(b => { s += String.fromCharCode(b); });
  return btoa(s);
}
function b64ToBytes(b64) {
  const s = atob(b64);
  const out = new Uint8Array(s.length);
  for (let i = 0; i < s.length; i++) out[i] = s.charCodeAt(i);
  return out;
}
function randSalt() {
  const a = new Uint8Array(16);
  if (window.crypto && crypto.getRandomValues) crypto.getRandomValues(a);
  else for (let i = 0; i < a.length; i++) a[i] = Math.floor(Math.random() * 256);
  return bytesToB64(a);
}

async function hashPassword(password, saltB64) {
  if (window.crypto && crypto.subtle) {
    try {
      const enc = new TextEncoder();
      const key = await crypto.subtle.importKey('raw', enc.encode(password), 'PBKDF2', false, ['deriveBits']);
      const bits = await crypto.subtle.deriveBits(
        { name: 'PBKDF2', salt: b64ToBytes(saltB64), iterations: 120000, hash: 'SHA-256' },
        key, 256
      );
      return 'pbkdf2$' + bytesToB64(new Uint8Array(bits));
    } catch (e) { /* fallback ниже */ }
  }
  let h1 = 0x811c9dc5, h2 = 0x1000193;
  const s = saltB64 + '|' + password;
  for (let round = 0; round < 5000; round++) {
    for (let i = 0; i < s.length; i++) {
      h1 = Math.imul(h1 ^ s.charCodeAt(i), 16777619) >>> 0;
      h2 = Math.imul(h2 + s.charCodeAt(i) * (round + 1), 2246822519) >>> 0;
    }
  }
  return 'fnv$' + h1.toString(16) + h2.toString(16);
}

const AVATAR_GRADIENTS = [
  ['#22D3EE', '#0EA5E9'],
  ['#FFB454', '#F97316'],
  ['#A78BFA', '#7C3AED'],
  ['#34D399', '#059669'],
  ['#FB7185', '#E11D48'],
  ['#60A5FA', '#2563EB']
];
function pickAvatar(email) {
  let h = 0;
  for (const c of String(email)) h = (h * 31 + c.charCodeAt(0)) >>> 0;
  const p = AVATAR_GRADIENTS[h % AVATAR_GRADIENTS.length];
  return 'linear-gradient(135deg,' + p[0] + ',' + p[1] + ')';
}
function initials(name) {
  const parts = String(name || '?').trim().split(/\s+/).filter(Boolean);
  return (((parts[0] || '?')[0]) + (parts[1] ? parts[1][0] : '')).toUpperCase();
}
function setAvatarEl(el, user) {
  el.textContent = initials(user.name);
  el.style.background = user.avatar || 'linear-gradient(135deg,#22D3EE,#38BDF8)';
}

function validateEmail(v) { return /^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(v); }
function passScore(p) {
  let s = 0;
  if (p.length >= 8) s++;
  if (/[A-Za-zА-Яа-я]/.test(p) && /[0-9]/.test(p)) s++;
  if (/[^A-Za-zА-Яа-я0-9]/.test(p)) s++;
  if (p.length >= 12) s++;
  return Math.min(s, 4);
}
function updateStrength(el, pass) {
  const score = pass ? Math.max(1, passScore(pass)) : 0;
  el.dataset.score = String(score);
}

function defaultCfg() {
  return {
    connMode: 'hybrid',
    pcUrl: getServerBase(),
    pcPin: '3826',
    workerUrl: DEFAULT_WORKER,
    modelName: 'gemini-3.5-flash-lite',
    provider: 'gemini',
    apiKeys: '',
    soul: DEFAULT_SOUL,
    dossier: 'Картотека пуста. Нажмите «Синхронизировать с ядром ПК».',
    lockMinutes: 15
  };
}
function loadUserData(id) {
  const base = defaultCfg();
  let merged = base;
  try {
    const raw = JSON.parse(localStorage.getItem(AUTH.dataPrefix + id) || 'null');
    if (raw && typeof raw === 'object') merged = Object.assign(base, raw);
  } catch (e) {}
  if (isUsableServerUrl(activeServer)) merged.pcUrl = normalizeServerUrl(activeServer);
  else if (!isUsableServerUrl(merged.pcUrl)) merged.pcUrl = defaultServerUrl();
  return merged;
}
function saveUserData() {
  if (currentUser && cfg) localStorage.setItem(AUTH.dataPrefix + currentUser.id, JSON.stringify(cfg));
  scheduleServerSync();
}

async function apiCall(path, opts, timeoutMs) {
  opts = opts || {};
  const ctrl = new AbortController();
  const tid = setTimeout(() => ctrl.abort(), timeoutMs || 8000);
  try {
    const headers = Object.assign({ 'Content-Type': 'application/json' }, opts.headers || {});
    if (authToken && opts.auth !== false) headers['Authorization'] = 'Bearer ' + authToken;
    const url = /^https?:\/\//i.test(path) ? path : getServerBase() + path;
    const r = await fetch(url, {
      method: opts.method || 'GET',
      headers: headers,
      body: opts.body ? JSON.stringify(opts.body) : undefined,
      cache: 'no-store',
      signal: ctrl.signal
    });
    const text = await r.text();
    let data = null;
    try { data = text ? JSON.parse(text) : null; } catch (e) { data = { raw: text }; }
    return { ok: r.ok, status: r.status, data: data };
  } finally {
    clearTimeout(tid);
  }
}

async function checkServer() {
  const candidates = serverCandidates();
  const results = await Promise.all(candidates.map(async u => ({ u: u, ok: await probeServer(u) })));
  const found = results.find(r => r.ok);
  if (found) {
    serverAvailable = true;
    const current = normalizeServerUrl(getServerBase());
    if (found.u !== current || !isUsableServerUrl(activeServer)) setServerBase(found.u);
    if (cfg) cfg.pcUrl = normalizeServerUrl(activeServer || found.u);
  } else {
    serverAvailable = false;
  }
  return serverAvailable;
}

function scheduleServerSync() {
  if (!serverAvailable || !authToken || !currentUser) return;
  clearTimeout(dataSyncTimer);
  dataSyncTimer = setTimeout(() => {
    apiCall('/api/account/data', { method: 'POST', body: { data: cfg } }, 10000).catch(() => {});
  }, 400);
}

async function cacheAccount(acc, password) {
  if (!password) return;
  const salt = randSalt();
  const passHash = await hashPassword(password, salt);
  const cached = {
    id: acc.id, name: acc.name, email: acc.email, salt: salt, passHash: passHash,
    avatar: acc.avatar, createdAt: acc.createdAt, lastLogin: acc.lastLogin || Date.now()
  };
  const i = accounts.findIndex(a => a.id === acc.id);
  if (i >= 0) accounts[i] = cached; else accounts.push(cached);
  saveAccounts();
}

function saveSession(remember) {
  const ttl = (remember ? 30 : 1) * 24 * 3600 * 1000;
  localStorage.setItem(AUTH.sessionKey, JSON.stringify({ accountId: currentUser.id, token: authToken || '', exp: Date.now() + ttl }));
}
function getSession() {
  try {
    const s = JSON.parse(localStorage.getItem(AUTH.sessionKey) || 'null');
    if (!s || !s.accountId || !s.exp) return null;
    if (Date.now() > s.exp) { localStorage.removeItem(AUTH.sessionKey); return null; }
    return s;
  } catch (e) { return null; }
}

async function createAccount(name, email, pass) {
  const salt = randSalt();
  const passHash = await hashPassword(pass, salt);
  const acc = {
    id: 'acc_' + Date.now().toString(36) + Math.random().toString(36).slice(2, 7),
    name: name,
    email: email,
    salt: salt,
    passHash: passHash,
    avatar: pickAvatar(email),
    createdAt: Date.now(),
    lastLogin: Date.now()
  };
  accounts.push(acc);
  saveAccounts();
  // Перенос старых настроек из localStorage в первый аккаунт
  if (accounts.length === 1) {
    const legacy = localStorage.getItem(AUTH.legacyKey);
    if (legacy) {
      try {
        JSON.parse(legacy);
        localStorage.setItem(AUTH.dataPrefix + acc.id, legacy);
        localStorage.removeItem(AUTH.legacyKey);
      } catch (e) {}
    }
  }
  return acc;
}

/* ================== ЭКРАН ВХОДА ================== */

function setAuthMode(mode) {
  document.querySelectorAll('#authTabs button').forEach(b => {
    b.classList.toggle('active', b.dataset.authTab === mode);
  });
  $('loginForm').classList.toggle('hidden', mode !== 'login');
  $('registerForm').classList.toggle('hidden', mode !== 'register');
  $('loginError').textContent = '';
  $('regError').textContent = '';
  setTimeout(() => {
    const f = mode === 'register' ? $('regName') : $('loginEmail');
    if (f && !f.value) f.focus();
  }, 80);
}

function showAuth(mode, notice) {
  document.body.classList.add('locked');
  $('authGate').classList.remove('hidden');
  $('app').classList.add('hidden');
  setAuthMode(mode || 'login');
  const n = $('authNotice');
  if (notice) { n.textContent = notice; n.classList.remove('hidden'); }
  else { n.textContent = ''; n.classList.add('hidden'); }
  if ((mode || 'login') === 'login' && currentUser) {
    $('loginEmail').value = currentUser.email;
    setTimeout(() => $('loginPass').focus(), 100);
  }
}

function enterApp(user, opts) {
  opts = opts || {};
  currentUser = user;
  cfg = loadUserData(user.id);
  document.body.classList.remove('locked');
  $('authGate').classList.add('hidden');
  $('app').classList.remove('hidden');
  applyConfigToUI();
  updateModeUI();
  updateAccountUI();
  updateConnectionUI();
  if (chatInitializedFor !== user.id) {
    initChat();
    chatInitializedFor = user.id;
  }
  setStatus(serverAvailable ? 'СВЯЗЬ С ПК: ОНЛАЙН' : 'АВТОНОМНЫЙ РЕЖИМ');
  $('loginPass').value = '';
  if (opts.welcomeNew) showToast('Аккаунт создан · добро пожаловать');
}

function lockApp(auto) {
  if (!currentUser) return;
  $('loginPass').value = '';
  showAuth('login', auto
    ? 'Сеанс заблокирован после паузы. Введите пароль аккаунта.'
    : 'Терминал заблокирован. Введите пароль аккаунта.');
}

function logout(notice) {
  localStorage.removeItem(AUTH.sessionKey);
  currentUser = null;
  cfg = null;
  authToken = '';
  chatInitializedFor = null;
  $('tab0').innerHTML = '';
  $('loginPass').value = '';
  $('loginEmail').value = '';
  showAuth('login', notice || 'Вы вышли из аккаунта.');
}

function updateAccountUI() {
  if (!currentUser || !cfg) return;
  setAvatarEl($('accAvatar'), currentUser);
  setAvatarEl($('headerAvatar'), currentUser);
  $('headerAvatar').title = currentUser.name;
  $('accName').textContent = currentUser.name;
  $('accEmail').textContent = currentUser.email;
  const created = new Date(currentUser.createdAt).toLocaleDateString('ru-RU', { day: '2-digit', month: 'long', year: 'numeric' });
  $('accMeta').textContent = 'Аккаунт создан ' + created;
  $('accNameInput').value = currentUser.name;
  const lockVal = String(cfg.lockMinutes == null ? 15 : cfg.lockMinutes);
  if ([...$('lockSelect').options].some(o => o.value === lockVal)) $('lockSelect').value = lockVal;
}
