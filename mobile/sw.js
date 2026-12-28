const CACHE_PREFIX = 'raya-prime-';
let currentCache = CACHE_PREFIX + '1.2.0';

self.addEventListener('install', e => {
  self.skipWaiting();
});

self.addEventListener('activate', e => {
  e.waitUntil(
    caches.keys().then(keys =>
      Promise.all(keys.filter(k => k !== currentCache).map(k => caches.delete(k)))
    ).then(() => self.clients.claim())
  );
});

self.addEventListener('message', async e => {
  if (e.data && e.data.type === 'OTA_UPDATE') {
    currentCache = CACHE_PREFIX + (e.data.version || Date.now());
    const keys = await caches.keys();
    await Promise.all(keys.map(k => caches.delete(k)));
    const cache = await caches.open(currentCache);
    await cache.addAll(['/', '/index.html', '/manifest.json']);
    if (e.source) {
      e.source.postMessage({ type: 'OTA_READY', version: e.data.version });
    }
  }
});

self.addEventListener('fetch', e => {
  if (e.request.method !== 'GET') return;
  const url = new URL(e.request.url);
  if (url.pathname.startsWith('/api/')) return;
  e.respondWith(
    fetch(e.request, { cache: 'no-store' })
      .then(resp => {
        const copy = resp.clone();
        caches.open(currentCache).then(c => c.put(e.request, copy));
        return resp;
      })
      .catch(() => caches.match(e.request))
  );
});
