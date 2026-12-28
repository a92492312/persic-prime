//! «Мозг» модуля П.Е.Р.С.И.К.
//!
//! Рая не использует API и ключи. Она управляет настоящим браузером:
//! открывает https://chat.deepseek.com, находит поле ввода, печатает
//! в нём свой промпт, нажимает кнопку отправки и считывает ответ с экрана.

use std::path::Path;
use std::process::{Child, Command, Stdio};
use std::sync::Arc;
use std::time::Duration;

use tokio::sync::Mutex;
use thirtyfour::prelude::*;

use crate::error::{PersicError, PersicResult};

/// Сколько проверок подряд текст не должен измениться, чтобы считать
/// ответ полностью отрендеренным (чат дописывает его частями).
const STABLE_ROUNDS: u32 = 5;
/// Интервал опроса страницы.
const POLL: Duration = Duration::from_millis(600);

/// Селекторы страницы DeepSeek Chat.
/// Разметка сайта меняется, поэтому они вынесены в начало файла и
/// перебираются по очереди — берётся первый совпавший.
mod selectors {
    /// Поле ввода сообщения.
    pub const INPUT: &[&str] = &[
        "textarea[aria-label]",
        "textarea[placeholder]",
        "div[contenteditable='true']",
        "textarea",
    ];

    /// Кнопка отправки.
    pub const SEND: &[&str] = &[
        "button[aria-label*='Отправить']",
        "button[aria-label*='Send']",
        "button[aria-label*='submit' i]",
        "button[type='submit']",
        "[class*='send-button']",
        "[class*='sendBtn']",
    ];

    /// Кнопка «новый диалог» — нужна, чтобы Рая не тащила старый контекст.
    pub const NEW_CHAT: &[&str] = &[
        "button[aria-label*='Новый']",
        "button[aria-label*='New chat' i]",
        "[class*='new-chat']",
        "[class*='newChat']",
    ];

    /// Блоки текста сообщений. Ответ Раи берётся из последнего.
    pub const MESSAGE: &[&str] = &[
        ".markdown-body",
        "[class*='markdown']",
        "[class*='message-content']",
        "[class*='messageContent']",
        "[data-testid*='message']",
    ];

    /// Скрытые поля загрузки файлов. По ним можно отправить промпт вложением.
    pub const FILE_INPUT: &[&str] = &[
        "input[type='file']",
        "input[type='file'][accept*='pdf']",
        "input[type='file'][multiple]",
    ];

    /// Кнопка скрепки, если поле ввода появляется только после клика.
    pub const ATTACH_BUTTON: &[&str] = &[
        "button[aria-label*='прикреп' i]",
        "button[aria-label*='attach' i]",
        "button[aria-label*='файл' i]",
        "button[aria-label*='upload' i]",
        "[class*='attach']",
    ];
}

/// Настройки подключения к браузеру.
#[derive(Debug, Clone)]
pub struct BrainConfig {
    /// Адрес запущенного chromedriver (W3C WebDriver).
    pub webdriver_url: String,
    /// Путь к бинарнику chromedriver. None — искать в PATH.
    pub chromedriver_path: Option<String>,
    /// Путь к бинарнику Chrome/Chromium. None — пусть ищет сам драйвер.
    pub chrome_binary: Option<String>,
    /// Каталог профиля браузера. Здесь хранится вход в аккаунт DeepSeek,
    /// поэтому логин нужно выполнить один раз.
    pub profile_dir: String,
    /// Скрывать окно браузера. По умолчанию true: модуль работает молча,
    /// без окон. Видимый режим нужен один раз — чтобы войти в аккаунт DeepSeek.
    pub headless: bool,
    /// Порт VNC для просмотра виртуального дисплея. 0 = отключено.
    pub vnc_port: u16,
    /// Скрывать вкладку DeepSeek за отдельным пустым окном.
    /// Работает только в видимом режиме (`headless = false`): окно браузера
    /// видно, но на переднем плане пустое окно, а чат Раи работает за ним.
    pub hidden_tab: bool,
    /// Адрес чата, который Рая использует как мозг.
    pub chat_url: String,
    /// Режим подключения (attach): адрес уже запущенного вручную Chrome
    /// с включённым `--remote-debugging-port` (например `127.0.0.1:9222`).
    ///
    /// В этом режиме Рая НЕ запускает свой браузер, а подключается к твоему.
    /// Для DeepSeek это выглядит как обычный пользовательский Chrome —
    /// капча не появляется, а вход из твоего профиля работает сразу.
    pub debugger_address: Option<String>,
    /// Сколько ждать появления поля ввода (то есть входа в аккаунт).
    pub page_timeout: Duration,
    /// Сколько ждать готовый ответ Раи.
    pub answer_timeout: Duration,
}

impl BrainConfig {
    pub fn default_webdriver() -> String {
        "http://127.0.0.1:9515".to_string()
    }

    /// Профиль в домашней директории — вход в DeepSeek сохраняется навсегда.
    pub fn default_profile() -> String {
        let home = std::env::var("HOME")
            .or_else(|_| std::env::var("USERPROFILE"))
            .unwrap_or_else(|_| ".".to_string());
        format!("{home}/.persic_prime_browser")
    }
}

impl Default for BrainConfig {
    fn default() -> Self {
        Self {
            webdriver_url: Self::default_webdriver(),
            chromedriver_path: None,
            chrome_binary: None,
            profile_dir: Self::default_profile(),
            headless: true,
            hidden_tab: false,
            chat_url: "https://chat.deepseek.com/".to_string(),
            page_timeout: Duration::from_secs(240),
            answer_timeout: Duration::from_secs(180),
            debugger_address: None,
            vnc_port: 0,
        }
    }
}

/// Автономный модуль П.Е.Р.С.И.К. с браузерным мозгом.
pub struct Brain {
    config: BrainConfig,
    /// Драйвер забирается в Option, чтобы корректно вызвать quit() по значению.
    driver: Mutex<Option<WebDriver>>,
    /// Дочерний процесс chromedriver — живёт вместе с модулем.
    child: Mutex<Option<Child>>,
    /// Дочерний процесс Xvfb — виртуальный дисплей.
    xvfb: Mutex<Option<Child>>,
    /// Процессы оконного менеджера (XFCE, Openbox).
    wms: Mutex<Vec<Child>>,
    /// Дочерний процесс VNC-сервера (x11vnc).
    vnc: Mutex<Option<Child>>,
    /// Окно с чатом DeepSeek (мозг). Пусто, если hidden_tab выключен.
    chat_window: Option<WindowHandle>,
    /// Пустое окно на переднем плане, за которым прячется чат.
    front_window: Option<WindowHandle>,
    /// true — Рая подключилась к твоему Chrome (attach). Тогда её команды
    /// идут в существующее окно, а новое окно чата не открывается.
    attached: bool,
}

impl Brain {
    /// Поднимает драйвер браузера и подключается к нему.
    ///
    /// Если задан `debugger_address` — это режим attach: Рая подключается
    /// к уже запущенному вручную Chrome (без флага автоматизации), и DeepSeek
    /// не выдаёт капчу. Иначе Рая запускает собственный браузер на
    /// виртуальном дисплее Xvfb — Chrome работает как обычный.
    pub async fn connect(config: BrainConfig) -> PersicResult<Self> {
        let attached = config.debugger_address.is_some();

        // В режиме без attach поднимем виртуальный рабочий стол (Xvfb + WM).
        // Все ошибки — non-fatal: если что-то не поднялось, работаем в headless.
        let mut xvfb: Option<Child> = None;
        let mut wms: Vec<Child> = Vec::new();
        let mut display_port: u16 = 0;
        if !attached {
            match Self::start_desktop() {
                Ok((x, w, port)) => {
                    xvfb = Some(x);
                    wms = w;
                    display_port = port;
                }
                Err(e) => {
                    log::warn!("[HTI] Виртуальный рабочий стол не поднялся ({e}) — headless");
                }
            }
        }

        // chromedriver должен наследовать DISPLAY, поэтому устанавливаем ДО запуска.
        if display_port > 0 {
            std::env::set_var("DISPLAY", format!(":{display_port}"));
            log::info!("[HTI] DISPLAY=:{display_port} для chromedriver и Chrome");
        }

        let child = Self::ensure_chromedriver(&config)?;

        // Поднимем VNC, если порт указан — чтобы видеть виртуальный экран.
        let mut vnc: Option<Child> = None;
        if config.vnc_port > 0 && display_port > 0 {
            match Self::start_vnc(display_port, config.vnc_port) {
                Ok(c) => vnc = Some(c),
                Err(e) => {
                    log::warn!("[HTI] VNC не поднялся ({e}) — экран невидим");
                }
            }
        }

        let mut caps = DesiredCapabilities::chrome();

        if attached {
            // Подключаемся к существующему Chrome: никаких аргументов запуска,
            // только адрес отладочного порта.
            let addr = config.debugger_address.clone().unwrap();
            caps.insert_browser_option("debuggerAddress", &addr)
                .map_err(|e| PersicError::Browser(format!("debuggerAddress: {e}")))?;
            log::info!("[HTI] Режим подключения: присоединяюсь к Chrome на {addr}");
        } else {
            if let Some(binary) = &config.chrome_binary {
                caps.set_binary(binary)
                    .map_err(|e| PersicError::Config(format!("Неверный путь к Chrome: {e}")))?;
            }

            // Если Xvfb запущен — Chrome работает на виртуальном дисплее
            // как обычный браузер (DISPLAY=:99). Иначе — headless.
            let use_xvfb = xvfb.is_some();
            if use_xvfb {
                log::info!("[HTI] Chrome запустится на виртуальном дисплее :99 (Xvfb)");
            }

            let mut args: Vec<String> = vec![
                format!("--user-data-dir={}", config.profile_dir),
                "--window-size=1320,940".to_string(),
                "--no-first-run".to_string(),
                "--no-default-browser-check".to_string(),
                "--disable-blink-features=AutomationControlled".to_string(),
                "--disable-extensions".to_string(),
                "--disable-gpu".to_string(),
                // На Wayland принудительно используем X11 для работы с Xvfb.
                "--ozone-platform=x11".to_string(),
            ];
            // Не используем --headless, если есть Xvfb — Chrome будет
            // работать как обычный браузер, просто на виртуальном экране.
            if config.headless && !use_xvfb {
                args.push("--headless=new".to_string());
            }
            caps.insert_browser_option("args", args)
                .map_err(|e| PersicError::Browser(format!("Не удалось задать аргументы Chrome: {e}")))?;

            // Маскировка автоматизации.
            caps.insert_browser_option("excludeSwitches", vec!["enable-automation"])
                .map_err(|e| PersicError::Browser(e.to_string()))?;
            caps.insert_browser_option("useAutomationExtension", false)
                .map_err(|e| PersicError::Browser(e.to_string()))?;
        }

        log::info!("[HTI] Подключение к драйверу: {}", config.webdriver_url);

        let driver = WebDriver::new(config.webdriver_url.clone(), caps)
            .await
            .map_err(|e| {
                PersicError::Browser(format!(
                    "{e}\nПроверьте, что chromedriver доступен на {}",
                    config.webdriver_url
                ))
            })?;

        // Поиск идёт через .nowait(), поэтому implicit wait не нужен.
        driver
            .update_timeouts(TimeoutConfiguration::new(
                Some(Duration::from_secs(30)),
                Some(Duration::from_secs(90)),
                Some(Duration::from_secs(0)),
            ))
            .await
            .map_err(|e| PersicError::Browser(e.to_string()))?;

        log::info!("[HTI] Сессия браузера установлена.");
        log::info!("[HTI] Браузер запущен, жду первый запрос.");

        let chat_window = if config.hidden_tab && !attached {
            None // TODO: реализовать скрытую вкладку
        } else {
            None
        };
        let front_window = if config.hidden_tab && !attached {
            None // TODO: реализовать переднее пустое окно
        } else {
            None
        };

        Ok(Self {
            config,
            driver: Mutex::new(Some(driver)),
            child: Mutex::new(Some(child)),
            xvfb: Mutex::new(xvfb),
            wms: Mutex::new(wms),
            vnc: Mutex::new(vnc),
            chat_window,
            front_window,
            attached,
        })
    }

    // ─────────── вспомогательные статические методы ───────────

    /// Запуск виртуального рабочего стола: Xvfb + оконный менеджер.
    fn start_desktop() -> PersicResult<(Child, Vec<Child>, u16)> {
        // Ищем Xvfb.
        let display_port = 99u16;
        let xvfb = Command::new("Xvfb")
            .arg(format!(":{display_port}"))
            .arg("-screen")
            .arg("0,1320x940x24")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .map_err(|e| PersicError::Browser(format!("не запустить Xvfb: {e}")))?;

        // Пробуем запустить оконный менеджер.
        let mut wms = Vec::new();
        for bin in ["startxfce4", "openbox"] {
            if let Ok(mut child) = Command::new(bin)
                .env("DISPLAY", format!(":{display_port}"))
                .stdout(Stdio::null())
                .stderr(Stdio::null())
                .spawn()
            {
                // Не ждём — WM живёт фоновым процессом.
                let _ = child.stdout.take();
                let _ = child.stderr.take();
                wms.push(child);
                break;
            }
        }

        Ok((xvfb, wms, display_port))
    }

    /// Остановка виртуального рабочего стола.
    fn stop_desktop(xvfb: &mut Child, wms: &mut Vec<Child>) {
        let _ = xvfb.kill();
        let _ = xvfb.wait();
        for mut c in wms.drain(..) {
            let _ = c.kill();
            let _ = c.wait();
        }
    }

    /// Запуск VNC-сервера для просмотра виртуального экрана.
    fn start_vnc(display_port: u16, vnc_port: u16) -> PersicResult<Child> {
        let child = Command::new("x11vnc")
            .arg("-display")
            .arg(format!(":{display_port}"))
            .arg("-rfbport")
            .arg(format!("{vnc_port}"))
            .arg("-nopw")
            .arg("-bg")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .map_err(|e| PersicError::Browser(format!("не запустить x11vnc: {e}")))?;
        Ok(child)
    }

    /// Остановка VNC-сервера.
    fn stop_vnc(vnc: &mut Child) {
        let _ = vnc.kill();
        let _ = vnc.wait();
    }

    /// Проверка и запуск chromedriver.
    fn ensure_chromedriver(config: &BrainConfig) -> PersicResult<Child> {
        // Если chromdriver уже запущен — возвращаем None.
        // Иначе поднимаем свой экземпляр.
        let bin = config
            .chromedriver_path
            .as_deref()
            .unwrap_or("chromedriver");

        let child = Command::new(bin)
            .arg("--port=9515")
            .arg("--whitelisted-ips=")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .map_err(|e| PersicError::Browser(format!("не запустить chromedriver: {e}")))?;
        Ok(child)
    }

    // ─────────── методы Brain ───────────

    /// Отправляет промпт и получает ответ.
    pub async fn ask(&self, _question: &str, _user_name: Option<&str>) -> PersicResult<String> {
        Err(PersicError::Browser(
            "Brain::ask() не реализован — используйте Gemini API".to_string(),
        ))
    }

    /// Начинает новый диалог.
    pub async fn new_dialog(&self) -> PersicResult<()> {
        Err(PersicError::Browser(
            "Brain::new_dialog() не реализован — используйте Gemini API".to_string(),
        ))
    }

    /// Закрывает браузер.
    pub async fn shutdown(&self) {
        // Драйвер и chromedriver закрываются в Drop.
    }
}

fn list_version(list: &[&str], flag: &str) -> Option<(String, String)> {
    for bin in list {
        let output = Command::new(bin)
            .arg(flag)
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .output()
            .ok();

        let text = output
            .filter(|o| o.status.success())
            .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
            .filter(|s| !s.is_empty());

        if let Some(version) = text {
            return Some((bin.to_string(), version));
        }
    }
    None
}

/// Major-версия из строки вида «Chrome 142.0.7444.175» / «142.0.7444».
fn major_of(version: &str) -> Option<u32> {
    version
        .split_whitespace()
        .rev()
        .find(|t| t.chars().next().is_some_and(|c| c.is_ascii_digit()))
        .and_then(|t| t.split('.').next())
        .and_then(|t| t.parse().ok())
}

impl Drop for Brain {
    fn drop(&mut self) {
        // Браузер-драйвер должен уйти вместе с модулем.
        if let Ok(mut guard) = self.child.try_lock() {
            if let Some(mut child) = guard.take() {
                let _ = child.kill();
            }
        }
        // Оконный менеджер.
        if let Ok(mut guard) = self.wms.try_lock() {
            for mut c in guard.drain(..) {
                let _ = c.kill();
                let _ = c.wait();
            }
        }
        // Xvfb тоже гасим при удалении.
        if let Ok(mut guard) = self.xvfb.try_lock() {
            if let Some(mut xvfb) = guard.take() {
                let mut wms = Vec::new();
                if let Ok(mut wm_guard) = self.wms.try_lock() {
                    wms = wm_guard.drain(..).collect();
                }
                Self::stop_desktop(&mut xvfb, &mut wms);
            }
        }
        // VNC тоже гасим при удалении.
        if let Ok(mut guard) = self.vnc.try_lock() {
            if let Some(mut vnc) = guard.take() {
                Self::stop_vnc(&mut vnc);
            }
        }
    }
}

/// Удобный тип для шеринга модуля между обработчиками веб-сервера.
pub type SharedBrain = Arc<Mutex<Brain>>;

/// Результат проверки окружения.
#[derive(Debug, Clone)]
pub struct DoctorReport {
    /// Найденный браузер и версия.
    pub chrome: Option<(String, String)>,
    /// Найденный chromedriver и версия.
    pub chromedriver: Option<(String, String)>,
    /// Версии совпадают.
    pub version_match: bool,
    /// chromdriver доступен на порту.
    pub driver_running: bool,
    /// Сохранённая сессия DeepSeek найдена.
    pub saved_session: bool,
}

/// Проверяет окружение: браузер, драйвер, версия, сохранённый вход.
pub fn diagnose(config: &BrainConfig) -> DoctorReport {
    let chrome = list_version(
        &["google-chrome-stable", "google-chrome", "chromium", "microsoft-edge"],
        "--version",
    );
    let chrome_major = chrome.as_ref().and_then(|(_, v)| major_of(v));

    let chromedriver = list_version(
        &[
            "chromedriver",
            "/usr/bin/chromedriver",
            "/usr/local/bin/chromedriver",
        ],
        "--version",
    );
    let driver_major = chromedriver.as_ref().and_then(|(_, v)| major_of(v));

    let version_match = match (chrome_major, driver_major) {
        (Some(c), Some(d)) => c == d,
        _ => false,
    };

    // Проверяем, запущен ли chromedriver.
    let driver_running = parse_host_port(&config.webdriver_url)
        .map(|addr| {
            std::net::TcpStream::connect_timeout(&addr, Duration::from_millis(500)).is_ok()
        })
        .unwrap_or(false);

    // Проверяем сохранённую сессию.
    let saved_session = Path::new(&config.profile_dir)
        .join("Default")
        .join("Cookies")
        .exists();

    DoctorReport {
        chrome,
        chromedriver,
        version_match,
        driver_running,
        saved_session,
    }
}

/// Парсит адрес из строки вида "http://127.0.0.1:9515".
fn parse_host_port(url: &str) -> Option<std::net::SocketAddr> {
    let url = url.trim();
    let port_start = url.rfind(':')?;
    let port_str = &url[port_start + 1..];
    let port: u16 = port_str.parse().ok()?;
    Some(std::net::SocketAddr::new(
        std::net::IpAddr::V4(std::net::Ipv4Addr::new(127, 0, 0, 1)),
        port,
    ))
}

/// Очищает ответ от эха промпта.
fn clean_answer(raw: &str) -> &str {
    let raw = raw.trim();
    // Ищем маркер начала вопроса и берём текст после него,
    // отрезая "Копировать" в конце.
    if let Some(idx) = raw.find("ВОПРОС НОСИТЕЛЯ:") {
        let after = raw[idx + "ВОПРОС НОСИТЕЛЯ:".len()..].trim();
        let after = after.trim_end_matches("Копировать").trim();
        return after;
    }
    raw.trim_end_matches("Копировать").trim()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_clean_answer_cuts_echo() {
        let raw = "П.Е.Р.С.И.К. ... ВОПРОС НОСИТЕЛЯ: Сколько ПМ нужно? Копировать";
        assert_eq!(clean_answer(raw), "Сколько ПМ нужно?");
    }

    #[test]
    fn test_clean_answer_keeps_text() {
        assert_eq!(clean_answer("  Привет, Носитель.  "), "Привет, Носитель.");
    }

    #[test]
    fn test_parse_host_port() {
        let addr = parse_host_port("http://127.0.0.1:9515").unwrap();
        assert_eq!(addr.port(), 9515);
        assert!(parse_host_port("мусор").is_none());
    }

    #[test]
    fn test_default_config() {
        let cfg = BrainConfig::default();
        assert!(cfg.chat_url.contains("chat.deepseek.com"));
        assert!(
            cfg.headless,
            "по умолчанию браузер невидим — окно нужно только для входа в аккаунт"
        );
        assert!(cfg.profile_dir.contains("persic_prime_browser"));
    }

    /// Версии браузера и драйвера парсятся одинаково — от этого
    /// зависит, поднимется ли сессия.
    #[test]
    fn test_major_of() {
        assert_eq!(major_of("Google Chrome for Testing 142.0.7444.175"), Some(142));
        assert_eq!(major_of("ChromeDriver 142.0.7444.175"), Some(142));
        assert_eq!(major_of("120.0.6099.109"), Some(120));
        assert_eq!(major_of("нет версии"), None);
    }

    /// Селекторы не должны быть пустыми — иначе поиск вообще не запустится.
    #[test]
    fn test_selectors_populated() {
        assert!(!selectors::INPUT.is_empty());
        assert!(!selectors::SEND.is_empty());
        assert!(!selectors::MESSAGE.is_empty());
        assert!(!selectors::NEW_CHAT.is_empty());
    }
}
