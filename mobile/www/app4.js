
function initSecurityWatchers() {
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) { hiddenAt = Date.now(); return; }
    if (hiddenAt && currentUser && !document.body.classList.contains('locked')) {
      const min = Number((cfg && cfg.lockMinutes) || 0);
      if (min > 0 && Date.now() - hiddenAt > min * 60000) lockApp(true);
      hiddenAt = 0;
    }
  });

  setInterval(() => {
    if (!currentUser || document.body.classList.contains('locked')) return;
    if (!getSession()) logout('Сеанс истёк. Войдите снова.');
  }, 60000);
}

(async function boot() {
  initUI();
  initSecurityWatchers();
  await checkServer();

  let session = getSession();
  let acc = null;
  if (session) {
    authToken = session.token || '';
    let tokenRejected = false;
    if (serverAvailable && authToken) {
      try {
        const r = await apiCall('/api/account/me', {}, 7000);
        if (r.ok && r.data && r.data.account) {
          const sacc = r.data.account;
          if (r.data.data) localStorage.setItem(AUTH.dataPrefix + sacc.id, JSON.stringify(r.data.data));
          const cached = accounts.find(a => a.id === sacc.id);
          if (cached) {
            cached.name = sacc.name;
            cached.avatar = sacc.avatar;
            saveAccounts();
          }
          acc = sacc;
        } else if (r.status === 401) {
          tokenRejected = true;
        }
      } catch (e) {}
    }
    if (!acc && !tokenRejected) acc = accounts.find(a => a.id === session.accountId) || null;
    if (!acc) {
      authToken = '';
      localStorage.removeItem(AUTH.sessionKey);
      session = null;
    }
  }
  if (acc) {
    enterApp(acc);
    if (serverAvailable && authToken) scheduleServerSync();
  } else {
    showAuth(accounts.length ? 'login' : 'register', accounts.length
      ? ''
      : 'Создайте первый аккаунт — он защитит настройки и память Райи.');
  }

  if ('serviceWorker' in navigator) navigator.serviceWorker.register('/sw.js').catch(() => {});
  setInterval(checkOTAUpdate, 60000);
  setTimeout(checkOTAUpdate, 2500);
  setInterval(async () => {
    if (!currentUser || document.hidden || document.body.classList.contains('locked')) return;
    const wasOnline = serverAvailable;
    const ok = await checkServer();
    updateConnectionUI();
    if (ok && !wasOnline) setStatus('СВЯЗЬ С ПК ВОССТАНОВЛЕНА');
    if (ok && authToken) scheduleServerSync();
  }, 45000);
})();
