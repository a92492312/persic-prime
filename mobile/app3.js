
/* ================== ИНИЦИАЛИЗАЦИЯ И СОБЫТИЯ ================== */

function initUI() {
  document.querySelectorAll('nav button').forEach(b => {
    b.addEventListener('click', () => switchTab(Number(b.dataset.tab)));
  });
  $('modeToggle').addEventListener('click', toggleMode);
  $('headerAvatar').addEventListener('click', () => switchTab(3));
  $('saveSoulBtn').addEventListener('click', () => saveLocalConfig(false));
  $('saveSysBtn').addEventListener('click', () => saveLocalConfig(false));
  if ($('testConnBtn')) $('testConnBtn').addEventListener('click', testConnection);

  // Вкладки авторизации
  document.querySelectorAll('#authTabs button').forEach(b => {
    b.addEventListener('click', () => setAuthMode(b.dataset.authTab));
  });

  // Показать/скрыть пароль
  document.querySelectorAll('.eye').forEach(btn => {
    btn.addEventListener('click', () => {
      const inp = $(btn.dataset.eye);
      const show = inp.type === 'password';
      inp.type = show ? 'text' : 'password';
      btn.textContent = show ? '🙈' : '👁';
    });
  });

  // Индикатор надёжности пароля
  $('regPass').addEventListener('input', () => updateStrength($('strengthReg'), $('regPass').value));
  $('newPass').addEventListener('input', () => updateStrength($('strengthNew'), $('newPass').value));

  // Вход
  $('loginForm').addEventListener('submit', async e => {
    e.preventDefault();
    const err = m => { $('loginError').textContent = m; };
    err('');
    const email = normalizeEmail($('loginEmail').value);
    const pass = $('loginPass').value;
    if (!validateEmail(email)) return err('Введите корректный e-mail.');
    if (!pass) return err('Введите пароль.');
    let acc = findAccount(email);
    if (!acc && !serverAvailable) return err('Аккаунт не найден. Перейдите к регистрации.');
    const btn = $('loginBtn');
    btn.disabled = true; btn.textContent = 'ПРОВЕРКА...';
    try {
      if (serverAvailable) {
        let r = null;
        try {
          r = await apiCall('/api/account/login', { method: 'POST', auth: false, body: { email: email, password: pass, remember: $('rememberMe').checked } }, 15000);
        } catch (e) { r = null; }
        if (r && r.ok && r.data && r.data.token) {
          const sacc = r.data.account;
          authToken = r.data.token;
          if (r.data.data) localStorage.setItem(AUTH.dataPrefix + sacc.id, JSON.stringify(r.data.data));
          await cacheAccount(sacc, pass);
          currentUser = sacc;
          saveSession($('rememberMe').checked);
          enterApp(sacc);
          return;
        }
        if (r && r.status === 401) { err('Неверный e-mail или пароль.'); return; }
        if (r && r.status === 404) { err('Аккаунт не найден. Перейдите к регистрации.'); return; }
        // если сервер недоступен (сеть/таймаут/404 API) — пробуем локальный кэш
      }
      if (!acc) return err('Аккаунт не найден. Перейдите к регистрации.');
      const h = await hashPassword(pass, acc.salt);
      if (h !== acc.passHash) {
        err('Неверный пароль. Попробуйте ещё раз.');
        return;
      }
      acc.lastLogin = Date.now();
      saveAccounts();
      currentUser = acc;
      authToken = '';
      saveSession($('rememberMe').checked);
      enterApp(acc);
    } catch (ex) {
      err('Ошибка проверки пароля: ' + ex.message);
    } finally {
      btn.disabled = false; btn.textContent = 'ВОЙТИ В ТЕРМИНАЛ';
    }
  });

  // Регистрация
  $('registerForm').addEventListener('submit', async e => {
    e.preventDefault();
    const err = m => { $('regError').textContent = m; };
    err('');
    const name = $('regName').value.trim();
    const email = normalizeEmail($('regEmail').value);
    const pass = $('regPass').value;
    const pass2 = $('regPass2').value;
    if (name.length < 2) return err('Введите имя (минимум 2 символа).');
    if (!validateEmail(email)) return err('Введите корректный e-mail.');
    if (findAccount(email)) return err('Аккаунт с таким e-mail уже существует. Войдите.');
    if (pass.length < 8) return err('Пароль должен быть не короче 8 символов.');
    if (pass !== pass2) return err('Пароли не совпадают.');
    const btn = $('registerBtn');
    btn.disabled = true; btn.textContent = 'СОЗДАНИЕ...';
    try {
      let acc = null;
      let serverData = null;
      if (serverAvailable) {
        let r = null;
        try {
          r = await apiCall('/api/account/register', { method: 'POST', auth: false, body: { name: name, email: email, password: pass, remember: true } }, 15000);
        } catch (e) { r = null; }
        if (r && r.ok && r.data && r.data.token) {
          acc = r.data.account;
          serverData = r.data.data || null;
          authToken = r.data.token;
          if (serverData) localStorage.setItem(AUTH.dataPrefix + acc.id, JSON.stringify(serverData));
          await cacheAccount(acc, pass);
        } else if (r && r.status === 409) {
          return err('Аккаунт с таким e-mail уже существует. Войдите.');
        } else if (r && r.status === 400) {
          return err((r.data && r.data.error) || 'Проверьте данные регистрации.');
        }
      }
      if (!acc) {
        acc = await createAccount(name, email, pass);
        authToken = '';
      }
      currentUser = acc;
      saveSession(true);
      $('registerForm').reset();
      updateStrength($('strengthReg'), '');
      enterApp(acc, { welcomeNew: true });
    } catch (ex) {
      err('Не удалось создать аккаунт: ' + ex.message);
    } finally {
      btn.disabled = false; btn.textContent = 'СОЗДАТЬ АККАУНТ';
    }
  });

  // Профиль: имя
  $('saveNameBtn').addEventListener('click', async () => {
    if (!currentUser) return;
    const name = $('accNameInput').value.trim();
    if (name.length < 2) return showToast('Имя слишком короткое', true);
    currentUser.name = name;
    const cached = accounts.find(a => a.id === currentUser.id);
    if (cached) { cached.name = name; saveAccounts(); }
    if (serverAvailable && authToken) {
      try {
        const r = await apiCall('/api/account/profile', { method: 'POST', body: { name: name } }, 8000);
        if (r.ok && r.data && r.data.account) { currentUser.name = r.data.account.name; if (cached) { cached.name = r.data.account.name; saveAccounts(); } }
      } catch (e) {}
    }
    updateAccountUI();
    showToast('Имя профиля обновлено');
  });

  // Безопасность: смена пароля
  $('changePassBtn').addEventListener('click', async () => {
    if (!currentUser) return;
    const err = m => { $('passError').textContent = m; };
    err('');
    const cur = $('curPass').value;
    const n1 = $('newPass').value;
    const n2 = $('newPass2').value;
    if (!cur) return err('Введите текущий пароль.');
    if (n1.length < 8) return err('Новый пароль — минимум 8 символов.');
    if (n1 === cur) return err('Новый пароль должен отличаться от текущего.');
    if (n1 !== n2) return err('Новые пароли не совпадают.');
    const btn = $('changePassBtn');
    btn.disabled = true; btn.textContent = 'ОБНОВЛЕНИЕ...';
    try {
      if (serverAvailable && authToken) {
        let r = null;
        try {
          r = await apiCall('/api/account/change-password', { method: 'POST', body: { current: cur, new: n1 } }, 15000);
        } catch (e) { r = null; }
        if (r && !r.ok) {
          err((r.data && r.data.error) || 'Сервер отклонил смену пароля.');
          return;
        }
      }
      const cached = accounts.find(a => a.id === currentUser.id);
      if (cached) {
        const h = await hashPassword(cur, cached.salt);
        if (h !== cached.passHash && !(serverAvailable && authToken)) { err('Текущий пароль неверный.'); return; }
        cached.salt = randSalt();
        cached.passHash = await hashPassword(n1, cached.salt);
        saveAccounts();
      } else if (!(serverAvailable && authToken)) {
        err('Локальный кэш аккаунта не найден.');
        return;
      }
      $('curPass').value = ''; $('newPass').value = ''; $('newPass2').value = '';
      updateStrength($('strengthNew'), '');
      showToast('Пароль изменён');
    } catch (ex) {
      err('Ошибка смены пароля: ' + ex.message);
    } finally {
      btn.disabled = false; btn.textContent = '🔑 СМЕНИТЬ ПАРОЛЬ';
    }
  });

  // Автоблокировка
  $('lockSelect').addEventListener('change', () => {
    if (!cfg) return;
    cfg.lockMinutes = Number($('lockSelect').value);
    saveUserData();
    showToast(cfg.lockMinutes ? 'Автоблокировка: ' + cfg.lockMinutes + ' мин' : 'Автоблокировка отключена');
  });

  // Выход
  $('logoutBtn').addEventListener('click', () => {
    if (serverAvailable && authToken) apiCall('/api/account/logout', { method: 'POST' }, 4000).catch(() => {});
    logout('Вы вышли из аккаунта.');
  });

  // Удаление аккаунта
  $('deleteAccBtn').addEventListener('click', async () => {
    if (!currentUser) return;
    if (!window.confirm('Удалить аккаунт «' + currentUser.email + '» и все его настройки/память без возможности восстановления?')) return;
    if (serverAvailable && authToken) {
      try { await apiCall('/api/account', { method: 'DELETE' }, 8000); } catch (e) {}
    }
    const id = currentUser.id;
    accounts = accounts.filter(a => a.id !== id);
    saveAccounts();
    localStorage.removeItem(AUTH.dataPrefix + id);
    localStorage.removeItem(AUTH.sessionKey);
    currentUser = null; cfg = null; authToken = ''; chatInitializedFor = null;
    $('tab0').innerHTML = '';
    showAuth(accounts.length ? 'login' : 'register', 'Аккаунт и его данные удалены.');
  });
}
