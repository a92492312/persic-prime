//! П.Е.Р.С.И.К. «ПРАЙМ» — точка входа модуля HTI.
//!
//!   cargo run -- gui                          графическое окно (Xvfb + Chrome)
//!   cargo run -- gui --vnc 5900               с VNC-экраном (подключись:5900)
//!   cargo run -- gui --attach 127.0.0.1:9222  графическое окно (attach к твоему Chrome)
//!   cargo run -- gui --gemini-key KEY          графическое окно (Gemini API)
//!   cargo run -- app                          терминал (TUI, Xvfb + Chrome)
//!   cargo run -- ask "вопрос"                  один вопрос (Xvfb + Chrome)
//!   cargo run -- ask "вопрос" --gemini-key KEY  один вопрос (Gemini API)
//!   cargo run -- persona                       текущее досье и путь к нему
//!   cargo run -- doctor                        проверка окружения

use clap::{Args, Parser, Subcommand};
use tokio::time::Duration;

use persic_prime::ai::{AccountManager, Agent, Brain, BrainConfig, Engine, GeminiConfig, Memory, Registry, Soul, ToolPolicy};
use persic_prime::ai::AgentEvent;

#[derive(Parser)]
#[command(author, version, about = "П.Е.Р.С.И.К. «ПРАЙМ» — фрактальная личность Райи Абер")]
struct Cli {
    #[command(subcommand)]
    cmd: Commands,
}

/// Переключатели подключения и прав инструментов.
#[derive(Args)]
struct Runtime {
    /// Подключиться к ТВОЕМУ Chrome с --remote-debugging-port (например
    /// 127.0.0.1:9222). Капча DeepSeek не появляется, вход берётся из
    /// твоего профиля.
    #[arg(long)]
    attach: Option<String>,

    /// Адрес chromedriver, если ты поднимаешь его отдельно
    #[arg(long)]
    webdriver_url: Option<String>,

    /// Путь к бинарнику chromedriver
    #[arg(long)]
    chromedriver: Option<String>,

    /// Путь к бинарнику Chrome / Chromium / Edge
    #[arg(long)]
    chrome: Option<String>,

    /// Каталог профиля браузера (вход сохраняется навсегда)
    #[arg(long)]
    profile: Option<String>,

    /// Показать окно браузера вместо фонового режима
    #[arg(long, default_value_t = false)]
    visible: bool,

    /// Разрешить Рае выполнять команды bash
    #[arg(long, default_value_t = false)]
    allow_shell: bool,

    /// Разрешить Рае менять собственное досье
    #[arg(long, default_value_t = false)]
    allow_self_edit: bool,

    /// Имя Носителя для обращений
    #[arg(long)]
    name: Option<String>,

    /// Имя аккаунта Gemini (из менеджера аккаунтов)
    #[arg(long)]
    account: Option<String>,

    /// Gemini API ключ (получить на https://aistudio.google.com/apikey)
    /// Переопределяет аккаунт, если указан.
    #[arg(long)]
    gemini_key: Option<String>,

    /// Модель Gemini (по умолчанию gemini-2.0-flash)
    #[arg(long, default_value = "gemini-2.0-flash")]
    gemini_model: String,

    /// Порт VNC для просмотра виртуального экрана (0 = выкл).
    /// Установи и запусти: sudo apt install x11vnc
    #[arg(long, default_value_t = 0)]
    vnc: u16,
}

impl Runtime {
    fn brain_config(&self) -> BrainConfig {
        BrainConfig {
            webdriver_url: self
                .webdriver_url
                .clone()
                .unwrap_or_else(BrainConfig::default_webdriver),
            chromedriver_path: self.chromedriver.clone(),
            chrome_binary: self.chrome.clone(),
            profile_dir: self
                .profile
                .clone()
                .unwrap_or_else(BrainConfig::default_profile),
            headless: !self.visible,
            debugger_address: self.attach.clone(),
            vnc_port: self.vnc,
            ..BrainConfig::default()
        }
    }

    fn policy(&self) -> ToolPolicy {
        ToolPolicy {
            allow_shell: self.allow_shell,
            allow_self_edit: self.allow_self_edit,
        }
    }

    /// Создаёт Engine: либо Browser (DeepSeek), либо Gemini API.
    /// Браузер запускается только при первом вызове — ленивая инициализация.
    async fn engine(&self) -> anyhow::Result<Engine> {
        // Приоритет: --gemini-key > --account > Browser
        if let Some(key) = &self.gemini_key {
            let config = GeminiConfig {
                api_key: key.clone(),
                model: self.gemini_model.clone(),
                ..GeminiConfig::default()
            };
            println!("[Gemini] Используем прямой API-ключ, модель: {}", config.model);
            return Ok(Engine::Gemini(config));
        }

        if let Some(ref account_name) = self.account {
            let accounts = AccountManager::open()?;
            let engine = Engine::from_account(&accounts, account_name).await?;
            let config = match &engine {
                Engine::Gemini(c) => c.clone(),
                Engine::Browser(_) => unreachable!(),
            };
            println!("[Gemini] Используем аккаунт: {account_name}, модель: {}", config.model);
            return Ok(engine);
        }

        let cfg = self.brain_config();
        println!("[HTI] Поднимаю браузер: {}", cfg.chat_url);
        let brain = Brain::connect(cfg).await?;
        Ok(Engine::Browser(brain))
    }

    /// Создаёт Engine и сразу открывает новый диалог.
    /// Вызывается только при первом запросе — не при старте.
    async fn engine_with_dialog(&self) -> anyhow::Result<Engine> {
        let engine = self.engine().await?;
        if let Engine::Browser(ref brain) = engine {
            brain.new_dialog().await?;
        }
        Ok(engine)
    }
}

#[derive(Args)]
struct AccountArgs {
    /// Имя аккаунта (для идентификации)
    #[arg(long)]
    name: Option<String>,

    /// Gemini API-ключ
    #[arg(long)]
    key: Option<String>,

    /// Модель Gemini (по умолчанию gemini-2.0-flash)
    #[arg(long)]
    model: Option<String>,
}

#[derive(Subcommand)]
enum Commands {
    /// Графическое окно Носителя (egui/eframe).
    Gui {
        #[command(flatten)]
        rt: Runtime,
    },

    /// Терминал Носителя: переписка, инструменты и самоулучшение Раи.
    App {
        #[command(flatten)]
        rt: Runtime,
    },

    /// Задать модулю один вопрос и получить ответ в консоль
    Ask {
        /// Вопрос Носителя
        question: String,

        #[command(flatten)]
        rt: Runtime,
    },

    /// Показать досье Раи и путь к нему
    Persona,

    /// Проверить окружение: браузер, драйвер, версия, сохранённый вход
    Doctor,

    /// Управление аккаунтами Gemini (хранятся в системном keyring)
    Accounts {
        /// Подкоманда: add, remove, list
        #[command(subcommand)]
        cmd: AccountCmd,
    },
}

#[derive(Subcommand)]
enum AccountCmd {
    /// Добавить аккаунт Gemini
    Add {
        #[command(flatten)]
        args: AccountArgs,
    },

    /// Удалить аккаунт
    Remove {
        /// Имя аккаунта для удаления
        name: String,
    },

    /// Список всех аккаунтов
    List,
}

fn main() -> anyhow::Result<()> {
    env_logger::init();
    let cli = Cli::parse();

    match cli.cmd {
        // GUI поднимает собственный tokio-рантайм внутри себя,
        // поэтому вызывается ВНЕ асинхронного контекста.
        Commands::Gui { rt } => {
            persic_prime::gui::run(rt.brain_config(), rt.policy(), rt.name)?;
        }

        // Всё остальное — обычные асинхронные команды.
        cmd => {
            tokio::runtime::Runtime::new()?.block_on(run_async(cmd))?;
        }
    }

    Ok(())
}

async fn run_async(cmd: Commands) -> anyhow::Result<()> {
    match cmd {
        Commands::Gui { .. } => unreachable!("GUI обрабатывается в main"),

        Commands::App { rt } => {
            persic_prime::tui::run(rt.brain_config(), rt.policy(), rt.name).await?;
        }

        Commands::Ask { question, rt } => {
            let soul = Soul::open()?;
            let registry = Registry::new(soul.clone(), rt.policy())?;

            // Браузер запускается только при первом запросе — не при старте.
            let engine = match rt.engine_with_dialog().await {
                Ok(e) => e,
                Err(e) => {
                    eprintln!("\n[Ошибка] не удалось запустить: {e}");
                    eprintln!("[VNC] Соединение активно. Перезапусти: cargo run -- ask \"вопрос\" --vnc 5900");
                    eprintln!("[Ctrl+C] чтобы выйти");
                    // Не exit — держим процесс живым, VNC работает.
                    loop {
                        tokio::time::sleep(Duration::from_secs(60)).await;
                    }
                }
            };

            let memory = Memory::open()?;
            let agent = Agent::new(&engine, &soul, &memory, &registry).with_user(rt.name.clone());
            let result = agent
                .run(&question, |ev| match ev {
                    AgentEvent::ToolStarted { tool, .. } => {
                        println!("[tool] → {tool}");
                    }
                    AgentEvent::ToolFinished { tool, ok, output } => {
                        println!(
                            "[tool] {} {tool}: {}",
                            if ok { "✓" } else { "✗" },
                            one_line(&output)
                        );
                    }
                    AgentEvent::Notice(text) => println!("[·] {text}"),
                    _ => {}
                })
                .await;

            match result {
                Ok(answer) => {
                    println!("\n─────── ОТВЕТ · РАЯ АБЕР ───────\n{answer}\n");
                    engine.shutdown().await;
                }
                Err(e) => {
                    eprintln!("\n[Ошибка] {e}");
                    eprintln!("[VNC] Соединение активно. Перезапусти: cargo run -- ask \"вопрос\" --vnc 5900");
                    // Не shutdown, не exit — держим процесс живым.
                    // Ctrl+C завершит процесс, дети перейдут к init (PID 1).
                    loop {
                        tokio::time::sleep(Duration::from_secs(60)).await;
                    }
                }
            }
        }

        Commands::Persona => {
            let soul = Soul::open()?;
            let text = soul.read_persona()?;
            println!("{}", soul.persona_path().display());
            println!("{}", "─".repeat(60));
            println!("{text}");
            println!("{}", "─".repeat(60));
            println!("символов: {}", text.chars().count());
            println!("версий в истории: {}", soul.versions().len());
        }

        Commands::Accounts { cmd } => {
            let accounts = AccountManager::open()?;
            let keyring_ok = AccountManager::keyring_available();

            if !keyring_ok {
                eprintln!("[ВНИМАНИЕ] системный keyring недоступен — ключи не сохранятся");
            }

            match cmd {
                AccountCmd::Add { args } => {
                    let name = args.name.ok_or_else(|| {
                        anyhow::anyhow!("укажите --name для нового аккаунта")
                    })?;
                    let key = args.key.ok_or_else(|| {
                        anyhow::anyhow!("укажите --key для нового аккаунта")
                    })?;
                    accounts.add(&name, &key, args.model.as_deref())?;
                    println!("[OK] аккаунт «{name}» добавлен (модель: {})", args.model.as_deref().unwrap_or("gemini-2.0-flash"));
                }
                AccountCmd::Remove { name } => {
                    accounts.remove(&name)?;
                    println!("[OK] аккаунт «{name}» удалён");
                }
                AccountCmd::List => {
                    let list = accounts.list()?;
                    if list.is_empty() {
                        println!("аккаунтов нет. Добавьте: accounts add --name my_account --key YOUR_KEY");
                    } else {
                        let count = list.len();
                        println!("аккаунты Gemini ({count}):");
                        for acc in &list {
                            println!("  {}  модель: {}", acc.name, acc.model);
                        }
                    }
                }
            }
        }

        Commands::Doctor => {
            let cfg = BrainConfig::default();
            let report = persic_prime::ai::diagnose(&cfg);

            println!("Проверка окружения модуля П.Е.Р.С.И.К.\n");

            match &report.chrome {
                Some((bin, ver)) => println!("  [OK]   Браузер:       {bin} — {ver}"),
                None => println!(
                    "  [НЕТ]  Браузер не найден.\n\
                     \x20        Установите Chrome, Chromium или Edge."
                ),
            }

            match &report.chromedriver {
                Some((bin, ver)) => println!("  [OK]   Драйвер:       {bin} — {ver}"),
                None => println!(
                    "  [НЕТ]  chromedriver не найден.\n\
                     \x20        Скачайте chromedriver той же версии, что и Chrome:\n\
                     \x20        https://googlechromelabs.github.io/chrome-for-testing/"
                ),
            }

            println!(
                "  [{}]   Порт драйвера:  {}",
                if report.driver_running { "OK" } else { "--" },
                cfg.webdriver_url
            );

            match report.saved_session {
                true => println!("  [OK]   Вход в чат:    сохранён в профиле"),
                false => println!("  [!!]   Вход в чат:    НЕ найден."),
            }

            // Проверка Xvfb.
            let xvfb_ok = std::process::Command::new("which")
                .arg("Xvfb")
                .output()
                .map(|o| o.status.success())
                .unwrap_or(false);
            if xvfb_ok {
                println!("  [OK]   Xvfb:          доступен (виртуальный дисплей)");
            } else {
                println!("  [НЕТ]  Xvfb:          не установлен.");
                println!("         Установи: sudo pacman -S xorg-xvfb xfce4 x11vnc");
            }

            // Проверка XFCE.
            let xfce_ok = std::process::Command::new("which")
                .arg("startxfce4")
                .output()
                .map(|o| o.status.success())
                .unwrap_or(false);
            if xfce_ok {
                println!("  [OK]   XFCE:          доступен (виртуальный рабочий стол)");
            } else {
                println!("  [!!]   XFCE:          не установлен (будет работать без WM)");
            }

            // Проверка x11vnc.
            let vnc_ok = std::process::Command::new("which")
                .arg("x11vnc")
                .output()
                .map(|o| o.status.success())
                .unwrap_or(false);
            if vnc_ok {
                println!("  [OK]   x11vnc:        доступен (удалённый экран)");
            } else {
                println!("  [НЕТ]  x11vnc:        не установлен.");
                println!("         Установи: sudo apt install x11vnc");
            }

            let soul = Soul::open()?;
            println!("  [OK]   Профиль:       {}", cfg.profile_dir);
            println!("  [OK]   Досье:         {}", soul.persona_path().display());

            // Проверка аккаунтов Gemini.
            match AccountManager::open().map(|a| a.list()) {
                Ok(Ok(list)) if !list.is_empty() => {
                    let names: Vec<&str> = list.iter().map(|a| &a.name).map(|s| s.as_str()).collect();
                    println!("  [OK]   Аккаунты:      {} ({})", list.len(), names.join(", "));
                }
                _ => {
                    println!("  [--]   Аккаунты:      нет — добавьте: accounts add --name my --key KEY");
                }
            }

            let keyring_available = AccountManager::keyring_available();
            println!(
                "  [{}]   Keyring:       {}",
                if keyring_available { "OK" } else { "--" },
                if keyring_available { "системное хранилище доступно" } else { "недоступен (ключи в CLI)" }
            );

            println!();
            if report.chrome.is_some() && report.chromedriver.is_some() {
                if !report.version_match {
                    println!(
                        "  ВНИМАНИЕ: версии браузера и драйвера различаются — сессия может\n\
                         \x20          не подняться."
                    );
                }
                println!("  Запуск графического окна (DeepSeek):");
                println!("      cargo run -- gui");
                println!("  Запуск терминала (TUI):");
                println!("      cargo run -- app");
                println!("  Один вопрос (без GUI):");
                println!("      cargo run -- ask \"вопрос\"");
                println!("  Запуск через Gemini API:");
                println!("      cargo run -- ask \"вопрос\" --gemini-key YOUR_KEY");
            } else {
                println!("  Браузер не установлен — используй Gemini API:");
                println!("      cargo run -- ask \"вопрос\" --gemini-key YOUR_KEY");
            }
        }
    }

    Ok(())
}

/// Переводит вывод инструмента в одну строку для консоли.
fn one_line(text: &str) -> String {
    let flat = text.replace('\n', " ");
    let cut: String = flat.chars().take(120).collect();
    if flat.chars().count() > cut.chars().count() {
        format!("{cut}…")
    } else {
        cut
    }
}
