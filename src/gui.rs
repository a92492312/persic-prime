//! Графическое окно модуля П.Е.Р.С.И.К. «ПРАЙМ»
//!
//! Интерфейс в стиле модуля Райи-Прайм: тёмно-синие панели,
//! бирюзовые голографические акценты, tech-стиль, сканлайны.

use std::time::Duration;

use arboard::Clipboard;
use eframe::egui::{
    self, Color32, FontData, FontFamily, FontInsert, FontPriority, InsertFontFamily, RichText,
    ScrollArea, TextEdit, Vec2,
};

use tokio::sync::mpsc::{unbounded_channel, UnboundedSender};

use crate::ai::{Agent, AgentEvent, Brain, BrainConfig, Engine, Memory, Registry, Soul, ToolPolicy};

/// Моноширинный шрифт для tech-стиля.
const CYRILLIC_FONT: &[u8] = include_bytes!("fonts/DejaVuSans.ttf");

// ═══════════════════════════════════════════════════════════════════════════
// ТЕМА «Райя-Прайм» — тёмно-синие панели + бирюзовые голографические акценты
// ═══════════════════════════════════════════════════════════════════════════
mod theme {
    use crate::gui::Color32;

    // ─── фоны ───
    pub const BG: Color32 = Color32::from_rgb(5, 10, 25);
    pub const PANEL: Color32 = Color32::from_rgb(8, 18, 40);
    pub const CARD: Color32 = Color32::from_rgb(12, 24, 50);
    pub const INPUT_BG: Color32 = Color32::from_rgb(5, 12, 30);

    // ─── фоны карточек сообщений ───
    pub const BG_USER: Color32 = Color32::from_rgb(15, 30, 10);
    pub const BG_RAYA: Color32 = Color32::from_rgb(5, 25, 35);
    pub const BG_SYSTEM: Color32 = Color32::from_rgb(10, 10, 25);
    pub const BG_ERROR: Color32 = Color32::from_rgb(35, 10, 10);
    pub const BG_TOOL: Color32 = Color32::from_rgb(10, 15, 40);

    // ─── текст ───
    /// Основной текст — светло-серо-голубой.
    pub const TEXT: Color32 = Color32::from_rgb(195, 215, 240);
    /// Вторичный текст — приглушённый.
    pub const TEXT_DIM: Color32 = Color32::from_rgb(100, 130, 170);
    /// Заголовки — белый.
    pub const TITLE: Color32 = Color32::from_rgb(230, 240, 255);

    // ─── бирюзовые акценты (основной) ───
    /// Основной бирюзовый — границы, заголовки.
    pub const ACCENT: Color32 = Color32::from_rgb(0, 230, 255);
    /// Бирюзовый — мягкий (свечение).
    pub const ACCENT_SOFT: Color32 = Color32::from_rgb(0, 180, 210);
    /// Бирюзовый — ответы Раи.
    pub const ACCENT_RAYA: Color32 = Color32::from_rgb(0, 255, 220);
    /// Янтарный — сообщения пользователя.
    pub const ACCENT_USER: Color32 = Color32::from_rgb(255, 190, 40);
    /// Коралловый — ошибки.
    pub const ACCENT_RED: Color32 = Color32::from_rgb(255, 70, 70);
    /// Индиго — инструменты.
    pub const ACCENT_TOOL: Color32 = Color32::from_rgb(120, 140, 255);
    /// Системный — голубой.
    pub const ACCENT_SYSTEM: Color32 = Color32::from_rgb(100, 200, 255);

    // ─── декор ───
    /// Цвет тонких границ.
    pub const BORDER: Color32 = Color32::from_rgb(0, 160, 200);
    /// Ширина обводки панелей.
    pub const BORDER_WIDTH: f32 = 1.5;
    /// Размер аватара.
    pub const AVATAR_BOX: f32 = 24.0;
}

// ═══════════════════════════════════════════════════════════════════════════
// Каналы
// ═══════════════════════════════════════════════════════════════════════════

enum Cmd {
    Ask(String),
    Improve(Option<String>),
    Reset,
    Reconnect {
        config: Box<BrainConfig>,
        policy: Box<ToolPolicy>,
        gemini_account: String,
        gemini_key: String,
        gemini_model: String,
        mode: String,
    },
    Quit,
}

// ═══════════════════════════════════════════════════════════════════════════
// Модель сообщений
// ═══════════════════════════════════════════════════════════════════════════

#[derive(Clone, Copy, PartialEq, Eq)]
enum EntryKind {
    User,
    Raya,
    System,
    Error,
    Tool,
    Note,
}

impl EntryKind {
    fn color(self) -> Color32 {
        match self {
            Self::User => theme::ACCENT_USER,
            Self::Raya => theme::ACCENT_RAYA,
            Self::System => theme::ACCENT_SYSTEM,
            Self::Error => theme::ACCENT_RED,
            Self::Tool => theme::ACCENT_TOOL,
            Self::Note => theme::TEXT_DIM,
        }
    }
    fn bg(self) -> Color32 {
        match self {
            Self::User => theme::BG_USER,
            Self::Raya => theme::BG_RAYA,
            Self::System | Self::Note => theme::BG_SYSTEM,
            Self::Error => theme::BG_ERROR,
            Self::Tool => theme::BG_TOOL,
        }
    }
}

struct Entry {
    who: String,
    body: String,
    time: String,
    kind: EntryKind,
}

// ═══════════════════════════════════════════════════════════════════════════
// Состояние окна
// ═══════════════════════════════════════════════════════════════════════════

#[derive(PartialEq, Clone, Copy)]
enum Tab {
    Chat,
    Dossier,
    Converter,
    Memory,
    Settings,
}

/// Карточка человека из досье.
#[derive(Clone, serde::Serialize, serde::Deserialize)]
struct DossierPerson {
    name: String,
    role: String,
    character: String,
    loyalty: String,
    skills: String,
    weaknesses: String,
    relations: String,
}

#[derive(PartialEq, Clone, Copy)]
enum BusyKind {
    None,
    Connecting,
    Thinking,
    Tool,
    Dossier,
}

impl BusyKind {
    fn label(self) -> &'static str {
        match self {
            Self::None => "",
            Self::Connecting => "подключение…",
            Self::Thinking => "Рая думает…",
            Self::Tool => "инструмент…",
            Self::Dossier => "переписываю досье…",
        }
    }
    fn is_busy(self) -> bool {
        !matches!(self, Self::None)
    }
}

pub struct App {
    // переписка
    entries: Vec<Entry>,
    input: String,
    history: Vec<String>,
    history_pos: usize,
    stick_bottom: bool,

    // журнал
    journal: Vec<String>,

    // состояние
    busy: BusyKind,
    status: String,
    tab: Tab,

    // досье
    soul: Soul,
    persona_text: String,
    persona_dirty: bool,

    // память
    memory_text: String,
    memory_dirty: bool,

    // настройки
    settings: Settings,
    accounts: crate::ai::AccountManager,
    account_list: Vec<crate::ai::Account>,
    /// Выбранный аккаунт для редактирования (индекс в account_list).
    edit_account_idx: Option<usize>,
    /// Квоты для аккаунтов (индекс -> квота).
    account_quotas: Vec<Option<crate::ai::QuotaInfo>>,
    /// Память Раи.
    memory: crate::ai::Memory,
    /// Данные формы создания нового аккаунта.
    new_account_name: String,
    new_account_key: String,
    new_account_model: String,
    /// Видна ли форма создания.
    show_new_account_form: bool,

    // ── конвертер ПМ-модулей ──
    converter_input: String,
    converter_output: String,
    converter_item_name: String,
    converter_pm_cost: String,
    converter_components: String,
    converter_notes: String,

    // ── досье людей ──
    dossier_people: Vec<DossierPerson>,
    /// Индекс редактируемой карточки (None = все свёрнуты).
    dossier_edit_idx: Option<usize>,
    dossier_new_name: String,
    dossier_new_role: String,
    dossier_new_character: String,
    dossier_new_loyalty: String,
    dossier_new_skills: String,
    dossier_new_weaknesses: String,
    dossier_new_relations: String,

    // каналы
    cmd_tx: UnboundedSender<Cmd>,
    ev_rx: tokio::sync::mpsc::UnboundedReceiver<AgentEvent>,
}

struct Settings {
    attach: String,
    chrome: String,
    profile: String,
    visible: bool,
    allow_shell: bool,
    allow_self_edit: bool,
    name: String,
    gemini_account: String,
    gemini_key: String,
    gemini_model: String,
    /// Режим мозга: "browser" (DeepSeek через браузер) или "gemini" (Google Gemini API).
    mode: String,
}

// ═══════════════════════════════════════════════════════════════════════════
// App
// ═══════════════════════════════════════════════════════════════════════════

impl App {
    fn new(
        soul: Soul,
        cmd_tx: UnboundedSender<Cmd>,
        ev_rx: tokio::sync::mpsc::UnboundedReceiver<AgentEvent>,
        settings: Settings,
    ) -> Self {
        let persona_text = soul.read_persona().unwrap_or_default();
        let memory_text = Self::read_memory(&soul);

        let (accounts, account_list) = match crate::ai::AccountManager::open()
            .or_else(|_| {
                crate::ai::AccountManager::with_root(
                    std::env::temp_dir().join("persic_prime_acct"),
                )
            }) {
            Ok(a) => {
                let list = a.list().unwrap_or_default();
                (a, list)
            }
            Err(_) => {
                // Крайний fallback, чтобы не паниковать при запуске.
                let a = crate::ai::AccountManager::with_root(
                    std::env::temp_dir().join("persic_empty"),
                )
                .expect("tempdir должен быть доступен");
                (a, Vec::new())
            }
        };

        let memory = match crate::ai::Memory::open() {
            Ok(m) => m,
            Err(_) => {
                // Крайний fallback, чтобы не паниковать при запуске.
                crate::ai::Memory::open().expect("memory должен быть доступен")
            }
        };

        let dossier_people = Self::read_dossier(&soul);

        let mut app = Self {
            entries: Vec::new(),
            input: String::new(),
            history: Vec::new(),
            history_pos: 0,
            stick_bottom: true,
            journal: Vec::new(),
            busy: BusyKind::Connecting,
            status: "подключение…".to_string(),
            tab: Tab::Chat,
            soul,
            persona_text,
            persona_dirty: false,
            memory_text,
            memory_dirty: false,
            settings,
            accounts,
            account_list,
            edit_account_idx: None,
            account_quotas: Vec::new(),
            memory,
            new_account_name: String::new(),
            new_account_key: String::new(),
            new_account_model: "gemini-2.0-flash".to_string(),
            show_new_account_form: false,
            // Конвертер ПМ-модулей
            converter_input: String::new(),
            converter_output: String::new(),
            converter_item_name: String::new(),
            converter_pm_cost: String::new(),
            converter_components: String::new(),
            converter_notes: String::new(),
            // Досье людей
            dossier_people,
            dossier_edit_idx: None,
            dossier_new_name: String::new(),
            dossier_new_role: String::new(),
            dossier_new_character: String::new(),
            dossier_new_loyalty: String::new(),
            dossier_new_skills: String::new(),
            dossier_new_weaknesses: String::new(),
            dossier_new_relations: String::new(),
            cmd_tx,
            ev_rx,
        };
        app.push_kind(
            EntryKind::System,
            "П.Е.Р.С.И.К.",
            "Графический терминал Носителя. Мозг — настоящий браузер, без API-ключей.\n\
             Досье живёт в файле, промпт уходит в чат вложением.\n\
             /help — список команд в строке ввода.",
        );
        app
    }

    fn read_memory(soul: &Soul) -> String {
        std::fs::read_to_string(soul.dir().join("notes").join("memory.md"))
            .unwrap_or_else(|_| "память пуста".to_string())
    }

    fn push_kind(&mut self, kind: EntryKind, who: &str, body: &str) {
        let time = chrono::Local::now().format("%H:%M").to_string();
        self.entries.push(Entry {
            who: who.to_string(),
            body: body.to_string(),
            time,
            kind,
        });
        self.stick_bottom = true;
    }

    fn push_user(&mut self, body: &str) {
        self.push_kind(EntryKind::User, "вы", body);
    }
    fn push_raya(&mut self, body: &str) {
        self.push_kind(EntryKind::Raya, "Рая", body);
    }
    fn push_sys(&mut self, body: &str) {
        self.push_kind(EntryKind::System, "·", body);
    }
    fn push_err(&mut self, body: &str) {
        self.push_kind(EntryKind::Error, "✗", body);
    }
    fn push_tool(&mut self, who: &str, body: &str) {
        self.push_kind(EntryKind::Tool, who, body);
    }

    // ─────────────────────────── события мозга ───────────────────────────

    fn drain_events(&mut self) -> bool {
        let mut any = false;
        while let Ok(ev) = self.ev_rx.try_recv() {
            any = true;
            match ev {
                AgentEvent::User(_) => {}
                AgentEvent::Thinking => {
                    self.busy = BusyKind::Thinking;
                    self.status = "Рая думает…".into();
                }
                AgentEvent::ToolStarted { tool, .. } => {
                    self.journal.push(format!("→ {tool}"));
                    self.busy = BusyKind::Tool;
                    self.status = format!("инструмент: {tool}");
                }
                AgentEvent::ToolFinished { tool, ok, output } => {
                    self.journal.push(format!("{} {tool}", if ok { "✓" } else { "✗" }));
                    let head = if ok { "инструмент" } else { "сбой" };
                    self.push_tool(&format!("{head}:{tool}"), &output);
                    self.status = format!("{tool} — готово");
                }
                AgentEvent::ToolFedBack { tool } => {
                    self.journal.push(format!("↩ {tool} → мозг"));
                    self.busy = BusyKind::Thinking;
                    self.status = "Рая думает…".into();
                }
                AgentEvent::Answer(text) => {
                    self.push_raya(&text);
                    self.busy = BusyKind::None;
                    self.status = "готов".into();
                }
                AgentEvent::Notice(text) => {
                    self.push_sys(&text);
                    if text.contains("подключена к браузеру") || text.trim() == "готов" {
                        self.busy = BusyKind::None;
                        self.status = "готов".into();
                    }
                }
                AgentEvent::Failure(text) => {
                    self.push_err(&text);
                    self.busy = BusyKind::None;
                    self.status = "ошибка".into();
                }
            }
        }
        any
    }

    // ─────────────────────────── ввод ───────────────────────────

    fn submit(&mut self) {
        let text = self.input.trim().to_string();
        if text.is_empty() {
            return;
        }
        self.input.clear();
        self.history.push(text.clone());
        self.history_pos = self.history.len();

        if let Some(rest) = text.strip_prefix('/') {
            self.command(rest);
            return;
        }

        self.push_user(&text);
        if self.cmd_tx.send(Cmd::Ask(text)).is_err() {
            self.push_err("задача мозга недоступна");
            return;
        }
        self.busy = BusyKind::Connecting;
        self.status = "отправка…".into();
    }

    /// Вставка из буфера обмена через arboard (работает на Wayland).
    fn paste(&mut self) {
        if let Ok(mut cb) = Clipboard::new() {
            if let Ok(text) = cb.get_text() {
                if !text.is_empty() {
                    self.input.push_str(&text);
                }
            }
        }
    }

    fn command(&mut self, line: &str) {
        let mut parts = line.splitn(2, ' ');
        let head = parts.next().unwrap_or("").trim().to_lowercase();
        let rest = parts.next().map(str::trim).filter(|s| !s.is_empty());

        match head.as_str() {
            "help" | "?" => self.push_kind(
                EntryKind::System,
                "команды",
                "/improve [пожелание] · /versions · /rollback [N] · /restore\n\
                 /file · /note <текст> · /memory · /dossier · /reset · /quit",
            ),
            "improve" => {
                let shown = rest
                    .as_ref()
                    .map(|f| format!(" с акцентом: {f}"))
                    .unwrap_or_default();
                if self
                    .cmd_tx
                    .send(Cmd::Improve(rest.map(String::from)))
                    .is_err()
                {
                    self.push_err("мозг недоступен");
                    return;
                }
                self.push_sys(&format!("улучшаю досье{shown}"));
                self.busy = BusyKind::Dossier;
                self.status = "переписываю досье…".into();
            }
            "reset" => {
                let _ = self.cmd_tx.send(Cmd::Reset);
                self.push_sys("новый диалог");
            }
            "versions" => {
                let vs = self.soul.versions();
                if vs.is_empty() {
                    self.push_sys("история версий пуста");
                } else {
                    let list: Vec<String> = vs
                        .iter()
                        .enumerate()
                        .map(|(i, p)| {
                            format!(
                                "{i}: {}",
                                p.file_name().unwrap_or_default().to_string_lossy()
                            )
                        })
                        .collect();
                    self.push_kind(EntryKind::System, "версии", &list.join("\n"));
                }
            }
            "rollback" => {
                let idx = rest.and_then(|s| s.parse::<usize>().ok());
                match self.soul.rollback(idx) {
                    Ok(p) => {
                        self.push_sys(&format!("откат на {}", p.display()));
                        self.refresh_persona();
                    }
                    Err(e) => self.push_err(&e.to_string()),
                }
            }
            "restore" => match self.soul.restore_default() {
                Ok(()) => {
                    self.push_sys("эталонное досье восстановлено");
                    self.refresh_persona();
                }
                Err(e) => self.push_err(&e.to_string()),
            },
            "file" => {
                let p = self.soul.persona_path();
                self.push_sys(&format!(
                    "досье: {} ({} симв.)",
                    p.display(),
                    self.persona_text.chars().count()
                ));
            }
            "note" => match rest {
                Some(text) => self.save_note(text),
                None => self.push_sys("использование: /note <текст>"),
            },
            "memory" => {
                self.refresh_memory();
                self.tab = Tab::Memory;
            }
            "dossier" => {
                match head.as_str() {
                    "dossier" | "d" => {
                        match rest.map(|s| s.to_lowercase()).as_deref() {
                            Some("analyze") | Some("a") => {
                                // Просим Раю проанализировать последние сообщения и обновить досье
                                let last_msgs: Vec<String> = self.entries.iter()
                                    .rev()
                                    .take(10)
                                    .filter(|e| matches!(e.kind, EntryKind::Raya))
                                    .map(|e| e.body.clone())
                                    .collect();
                                if last_msgs.is_empty() {
                                    self.push_sys("нет сообщений для анализа");
                                } else {
                                    let query = format!(
                                        "ДОСЬЕ: проанализируй последние сообщения и обнови информацию о людях.\n\n{}\n\n\
                                         Если упомянуты новые люди — добавь их в досье.\n\
                                         Если есть обновления о существующих — обнови их записи.\n\
                                         Формат ответа: [ДОСЬЕ: ИМЯ] → роль, характер, лояльность, навыки, слабости, отношения.",
                                        last_msgs.join("\n---\n")
                                    );
                                    self.input = query;
                                    self.tab = Tab::Chat;
                                }
                            }
                            Some("save") | Some("s") => {
                                self.save_dossier();
                                self.push_sys(&format!("досье сохранено: {} людей", self.dossier_people.len()));
                            }
                            Some("list") | Some("l") => {
                                if self.dossier_people.is_empty() {
                                    self.push_sys("досье пусто");
                                } else {
                                    let list: Vec<String> = self.dossier_people.iter()
                                        .map(|p| format!("  👤 {} — {}", p.name, p.role))
                                        .collect();
                                    self.push_kind(EntryKind::System, "досье", &list.join("\n"));
                                }
                            }
                            Some("clear") | Some("c") => {
                                let count = self.dossier_people.len();
                                self.dossier_people.clear();
                                self.save_dossier();
                                self.push_sys(&format!("досье очищено: удалено {count} записей"));
                            }
                            _ => {
                                self.push_kind(
                                    EntryKind::System,
                                    "досье",
                                    "/dossier analyze — анализировать последние сообщения и обновить досье\n\
                                     /dossier save — сохранить текущее досье\n\
                                     /dossier list — список людей в досье\n\
                                     /dossier clear — очистить досье",
                                );
                            }
                        }
                    }
                    _ => {
                        // Проверяем, не является ли rest командой "dossier"
                        if let Some(r) = rest {
                            if r.to_lowercase().starts_with("dossier") {
                                let subcmd = r.trim_start_matches("dossier").trim();
                                if subcmd.is_empty() {
                                    self.push_kind(
                                        EntryKind::System,
                                        "досье",
                                        "/dossier analyze — анализировать последние сообщения\n\
                                         /dossier save — сохранить\n\
                                         /dossier list — список\n\
                                         /dossier clear — очистить",
                                    );
                                } else {
                                    // Передаём подкоманду
                                    let sub = subcmd.to_lowercase();
                                    match sub.as_str() {
                                        "analyze" | "a" => {
                                            let last_msgs: Vec<String> = self.entries.iter()
                                                .rev()
                                                .take(10)
                                                .filter(|e| matches!(e.kind, EntryKind::Raya))
                                                .map(|e| e.body.clone())
                                                .collect();
                                            if last_msgs.is_empty() {
                                                self.push_sys("нет сообщений для анализа");
                                            } else {
                                                let query = format!(
                                                    "ДОСЬЕ: проанализируй последние сообщения и обнови информацию о людях.\n\n{}\n\n\
                                                     Если упомянуты новые люди — добавь их в досье.\n\
                                                     Если есть обновления о существующих — обнови их записи.",
                                                    last_msgs.join("\n---\n")
                                                );
                                                self.input = query;
                                                self.tab = Tab::Chat;
                                            }
                                        }
                                        "save" | "s" => {
                                            self.save_dossier();
                                            self.push_sys(&format!("досье сохранено: {} людей", self.dossier_people.len()));
                                        }
                                        "list" | "l" => {
                                            if self.dossier_people.is_empty() {
                                                self.push_sys("досье пусто");
                                            } else {
                                                let list: Vec<String> = self.dossier_people.iter()
                                                    .map(|p| format!("  👤 {} — {}", p.name, p.role))
                                                    .collect();
                                                self.push_kind(EntryKind::System, "досье", &list.join("\n"));
                                            }
                                        }
                                        "clear" | "c" => {
                                            let count = self.dossier_people.len();
                                            self.dossier_people.clear();
                                            self.save_dossier();
                                            self.push_sys(&format!("досье очищено: удалено {count} записей"));
                                        }
                                        _ => self.push_sys(&format!("неизвестная подкоманда: /dossier {subcmd}")),
                                    }
                                }
                            } else {
                                self.push_sys(&format!("неизвестная команда: /{}", head));
                            }
                        } else {
                            self.push_sys(&format!("неизвестная команда: /{}", head));
                        }
                    }
                }
            }
            "quit" | "exit" => {
                let _ = self.cmd_tx.send(Cmd::Quit);
            }
            other => self.push_sys(&format!("неизвестная команда: /{other}")),
        }
    }

    // ─────────────────────────── файловые операции ───────────────────────────

    fn refresh_persona(&mut self) {
        self.persona_text = self.soul.read_persona().unwrap_or_default();
        self.persona_dirty = false;
    }

    fn save_persona(&mut self) {
        match self.soul.write_persona(&self.persona_text, true) {
            Ok(_) => {
                self.push_sys("досье сохранено");
                self.persona_dirty = false;
            }
            Err(e) => self.push_err(&e.to_string()),
        }
    }

    fn refresh_memory(&mut self) {
        self.memory_text = Self::read_memory(&self.soul);
        self.memory_dirty = false;
    }

    fn save_memory(&mut self) {
        let path = self.soul.dir().join("notes").join("memory.md");
        let res = (|| -> std::io::Result<()> {
            if let Some(parent) = path.parent() {
                std::fs::create_dir_all(parent)?;
            }
            std::fs::write(&path, &self.memory_text)
        })();
        match res {
            Ok(()) => {
                self.memory_dirty = false;
                self.push_sys("память сохранена");
            }
            Err(e) => self.push_err(&format!("не записать: {e}")),
        }
    }

    fn save_note(&mut self, text: &str) {
        use std::io::Write;
        let path = self.soul.dir().join("notes").join("memory.md");
        let res = (|| -> std::io::Result<()> {
            if let Some(parent) = path.parent() {
                std::fs::create_dir_all(parent)?;
            }
            let stamp = chrono::Local::now().format("%Y-%m-%d %H:%M");
            let mut f = std::fs::OpenOptions::new()
                .create(true)
                .append(true)
                .open(&path)?;
            f.write_all(format!("- [{stamp}] {text}\n").as_bytes())
        })();
        match res {
            Ok(()) => {
                self.push_sys("заметка добавлена");
                self.refresh_memory();
            }
            Err(e) => self.push_err(&format!("не записать: {e}")),
        }
    }

    // ── досье людей: файл ──

    fn dossier_path(soul: &Soul) -> std::path::PathBuf {
        soul.dir().join("notes").join("dossier.json")
    }

    fn read_dossier(soul: &Soul) -> Vec<DossierPerson> {
        let path = Self::dossier_path(soul);
        match std::fs::read_to_string(&path) {
            Ok(json) => match serde_json::from_str(&json) {
                Ok(people) => people,
                Err(_) => Vec::new(),
            },
            Err(_) => Vec::new(),
        }
    }

    fn save_dossier(&self) {
        let path = Self::dossier_path(&self.soul);
        if let Some(parent) = path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        let json = serde_json::to_string_pretty(&self.dossier_people).unwrap_or_default();
        let _ = std::fs::write(&path, json);
    }

    fn do_reconnect(&mut self) {
        let cfg = self.settings.build_config();
        let policy = self.settings.build_policy();
        let cmd = Cmd::Reconnect {
            config: Box::new(cfg),
            policy: Box::new(policy),
            gemini_account: self.settings.gemini_account.clone(),
            gemini_key: self.settings.gemini_key.clone(),
            gemini_model: self.settings.gemini_model.clone(),
            mode: self.settings.mode.clone(),
        };
        if self.cmd_tx.send(cmd).is_err() {
            self.push_err("не удалось отправить команду переподключения");
            return;
        }
        self.busy = BusyKind::Connecting;
        self.status = "переподключение…".into();
    }

    // ─────────────────────────── отрисовка: каркас ───────────────────────────

    fn draw(&mut self, ui: &mut egui::Ui) {
        // ── Верхняя панель (прозрачная HUD) ──
        egui::Panel::top("top_bar").show(ui, |ui| {
            // Прозрачный фон панели
            ui.style_mut().visuals.extreme_bg_color = Color32::TRANSPARENT;
            ui.style_mut().visuals.widgets.inactive.bg_stroke = egui::Stroke::new(1.5, theme::BORDER);
            ui.style_mut().spacing.item_spacing.x = 14.0;

            // Бирюзовая линия сверху
            let top = ui.min_rect().top();
            ui.painter().hline(
                ui.max_rect().x_range(),
                top,
                egui::Stroke::new(2.0, theme::ACCENT),
            );
            ui.add_space(4.0);

            ui.horizontal(|ui| {
                // Логотип — куб с экраном
                ui.label(
                    RichText::new("◈")
                        .color(theme::ACCENT)
                        .size(18.0)
                        .strong(),
                );
                ui.label(
                    RichText::new("П.Е.Р.С.И.К. ПРАЙМ")
                        .color(theme::ACCENT_RAYA)
                        .size(16.0)
                        .strong()
                        .family(FontFamily::Monospace),
                );
                ui.label(
                    RichText::new("· РАЙЯ")
                        .color(theme::ACCENT_SOFT)
                        .size(12.0)
                        .family(FontFamily::Monospace),
                );

                ui.add_space(8.0);
                ui.separator();
                ui.add_space(8.0);

                // Вкладки — tech-стиль
                let mut tab_btn = |ui: &mut egui::Ui, cur: &mut Tab, val: Tab, txt: &str| {
                    let is_active = *cur == val;
                    let text = if is_active {
                        RichText::new(format!("[{txt}]"))
                            .color(theme::ACCENT)
                            .size(13.0)
                            .strong()
                            .family(FontFamily::Monospace)
                    } else {
                        RichText::new(format!("[{txt}]"))
                            .color(theme::TEXT_DIM)
                            .size(13.0)
                            .family(FontFamily::Monospace)
                    };
                    if ui.selectable_label(is_active, text).clicked() {
                        *cur = val;
                    }
                };
                tab_btn(ui, &mut self.tab, Tab::Chat, "чат");
                tab_btn(ui, &mut self.tab, Tab::Dossier, "досье");
                tab_btn(ui, &mut self.tab, Tab::Converter, "конвертер");
                tab_btn(ui, &mut self.tab, Tab::Memory, "память");
                tab_btn(ui, &mut self.tab, Tab::Settings, "настройки");

                // Индикатор статуса
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    let dot = if self.busy.is_busy() { "◉" } else { "○" };
                    let col = if self.busy.is_busy() {
                        theme::ACCENT
                    } else {
                        theme::ACCENT_RAYA
                    };
                    ui.label(
                        RichText::new(dot)
                            .size(14.0)
                            .color(col)
                            .family(FontFamily::Monospace),
                    );
                });
            });
        });

        // ── Нижняя панель (прозрачная HUD) ──
        egui::Panel::bottom("status").show(ui, |ui| {
            ui.style_mut().visuals.extreme_bg_color = Color32::TRANSPARENT;
            ui.style_mut().spacing.item_spacing.x = 10.0;
            ui.horizontal(|ui| {
                if self.busy.is_busy() {
                    ui.spinner();
                }
                ui.label(
                    RichText::new(&self.status)
                        .size(12.0)
                        .color(theme::TEXT_DIM)
                        .family(FontFamily::Monospace),
                );
                ui.separator();
                ui.label(
                    RichText::new(format!(
                        "досье: {}",
                        self.soul.persona_path().display()
                    ))
                    .color(theme::TEXT_DIM)
                    .size(11.0)
                    .family(FontFamily::Monospace),
                );
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    let attach = if self.settings.attach.trim().is_empty() {
                        "browser"
                    } else {
                        self.settings.attach.trim()
                    };
                    let model = if self.settings.gemini_model.trim().is_empty() {
                        "browser"
                    } else {
                        self.settings.gemini_model.trim()
                    };
                    ui.label(
                        RichText::new(format!("{attach} · {model}"))
                            .color(theme::TEXT_DIM)
                            .size(11.0)
                            .family(FontFamily::Monospace),
                    );
                });
            });
        });

        // ── Правая панель (журнал, прозрачная HUD) ──
        if self.tab == Tab::Chat {
            egui::Panel::right("journal")
                .default_size(260.0)
                .show(ui, |ui| {
                    // Прозрачный фон панели
                    ui.style_mut().visuals.extreme_bg_color = Color32::TRANSPARENT;
                    ui.style_mut().visuals.widgets.inactive.bg_stroke = egui::Stroke::new(1.5, theme::BORDER);

                    // Вертикальная граница слева
                    let rect = ui.max_rect();
                    ui.painter().vline(
                        rect.left(),
                        rect.y_range(),
                        egui::Stroke::new(1.5, theme::BORDER),
                    );

                    ui.style_mut().spacing.item_spacing.y = 6.0;
                    ui.horizontal(|ui| {
                        ui.label(
                            RichText::new("┌── ИНСТРУМЕНТЫ ──┐")
                                .color(theme::ACCENT)
                                .size(11.0)
                                .strong()
                                .family(FontFamily::Monospace),
                        );
                        ui.with_layout(
                            egui::Layout::right_to_left(egui::Align::Center),
                            |ui| {
                                if ui
                                    .small_button("×")
                                    .on_hover_text("очистить журнал")
                                    .clicked()
                                {
                                    self.journal.clear();
                                }
                            },
                        );
                    });
                    ui.separator();
                    ScrollArea::vertical()
                        .stick_to_bottom(true)
                        .auto_shrink([false, false])
                        .show(ui, |ui| {
                            if self.journal.is_empty() {
                                ui.label(
                                    RichText::new("  [ пусто ]")
                                        .color(theme::TEXT_DIM)
                                        .size(11.0)
                                        .family(FontFamily::Monospace),
                                );
                            }
                            for entry in &self.journal {
                                ui.label(
                                    RichText::new(entry)
                                        .color(theme::ACCENT_TOOL)
                                        .size(11.0)
                                        .family(FontFamily::Monospace),
                                );
                            }
                        });
                });
        }

        // ── Центральная область (прозрачный HUD-фон) ──
        egui::CentralPanel::default().show(ui, |ui| {
            // Полностью прозрачный фон — как HUD в Minecraft
            ui.style_mut().visuals.extreme_bg_color = Color32::TRANSPARENT;
            ui.style_mut().visuals.faint_bg_color = Color32::TRANSPARENT;
            ui.style_mut().visuals.panel_fill = Color32::TRANSPARENT;
            ui.style_mut().spacing.item_spacing.y = 8.0;
            match self.tab {
                Tab::Chat => self.draw_chat(ui),
                Tab::Dossier => self.draw_dossier(ui),
                Tab::Converter => self.draw_converter(ui),
                Tab::Memory => self.draw_memory(ui),
                Tab::Settings => self.draw_settings(ui),
            }
        });
    }

    // ─────────────────────────── чат ───────────────────────────

    fn draw_chat(&mut self, ui: &mut egui::Ui) {
        // Пользователь проскроллил вверх — отключаем автоприлипание.
        if ui.input(|i| i.smooth_scroll_delta.y > 0.0) {
            self.stick_bottom = false;
        }
        if ui.input(|i| i.key_pressed(egui::Key::End)) {
            self.stick_bottom = true;
        }

        let mut copy_payload: Option<String> = None;

        ScrollArea::vertical()
            .stick_to_bottom(self.stick_bottom)
            .auto_shrink([false, false])
            .show(ui, |ui| {
                ui.style_mut().spacing.item_spacing.y = 6.0;
                for e in &self.entries {
                    Self::draw_message_card(ui, e, &mut copy_payload);
                }

                if self.busy.is_busy()
                    && matches!(
                        self.busy,
                        BusyKind::Thinking | BusyKind::Connecting | BusyKind::Dossier
                    )
                {
                    ui.horizontal(|ui| {
                        ui.spinner();
                        ui.label(
                            RichText::new(self.busy.label())
                                .color(theme::ACCENT_RAYA)
                                .family(FontFamily::Monospace)
                                .size(12.0),
                        );
                    });
                }
            });

        if let Some(text) = copy_payload {
            if let Ok(mut cb) = Clipboard::new() {
                let _ = cb.set_text(text.clone());
            }
            self.push_sys("скопировано в буфер");
        }

        // ── Ввод ──
        ui.separator();
        ui.horizontal(|ui| {
            let edit = TextEdit::singleline(&mut self.input)
                .hint_text(RichText::new("вопрос Носителя или /команда…").color(theme::TEXT_DIM))
                .lock_focus(true)
                .desired_width(f32::INFINITY)
                .margin(egui::vec2(10.0, 8.0));
            let resp = ui.add(edit);

            // Ctrl+V — вставка через arboard (работает на Wayland)
            if resp.has_focus() && ui.input(|i| i.modifiers.command) && ui.input(|i| i.key_pressed(egui::Key::V)) {
                self.paste();
                resp.request_focus();
            }

            let enter = ui.input(|i| i.key_pressed(egui::Key::Enter));
            if resp.has_focus() && enter {
                self.submit();
                resp.request_focus();
            }

            if ui
                .button(RichText::new("➤").size(16.0).color(theme::ACCENT))
                .clicked()
            {
                self.submit();
            }
        });

        // История стрелками.
        if ui.input(|i| i.key_pressed(egui::Key::ArrowUp)) && self.history_pos > 0 {
            self.history_pos -= 1;
            self.input = self.history[self.history_pos].clone();
        }
        if ui.input(|i| i.key_pressed(egui::Key::ArrowDown)) {
            if self.history_pos + 1 < self.history.len() {
                self.history_pos += 1;
                self.input = self.history[self.history_pos].clone();
            } else {
                self.history_pos = self.history.len();
                self.input.clear();
            }
        }
    }

    fn draw_message_card(ui: &mut egui::Ui, e: &Entry, copy: &mut Option<String>) {
        let bg = e.kind.bg();
        let color = e.kind.color();
        let initial = e.who.chars().next().unwrap_or('·').to_string();

        egui::Frame::default()
            .fill(bg)
            .corner_radius(egui::CornerRadius::same(2))
            .stroke(egui::Stroke::new(1.0, theme::BORDER))
            .inner_margin(egui::Margin::symmetric(10, 8))
            .show(ui, |ui| {
                ui.set_width(ui.available_width());
                ui.horizontal(|ui| {
                    // Аватар — квадратный, tech-стиль
                    let (rect, _) = ui.allocate_exact_size(
                        egui::vec2(theme::AVATAR_BOX, theme::AVATAR_BOX),
                        egui::Sense::hover(),
                    );
                    let c = rect.center();
                    // Квадратный аватар вместо круга
                    let r = rect.shrink(2.0);
                    ui.painter().rect_filled(r, egui::CornerRadius::same(2), color.gamma_multiply(0.18));
                    ui.painter().rect_stroke(r, egui::CornerRadius::same(2), egui::Stroke::new(1.0, color), egui::StrokeKind::Middle);
                    ui.painter().text(
                        c,
                        egui::Align2::CENTER_CENTER,
                        initial,
                        egui::FontId::monospace(12.0),
                        color,
                    );

                    ui.vertical(|ui| {
                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new(&e.who)
                                    .color(color)
                                    .strong()
                                    .size(12.0)
                                    .family(FontFamily::Monospace),
                            );
                            ui.label(
                                RichText::new(&e.time)
                                    .color(theme::TEXT_DIM)
                                    .size(10.0)
                                    .family(FontFamily::Monospace),
                            );
                            ui.with_layout(
                                egui::Layout::right_to_left(egui::Align::Center),
                                |ui| {
                                    let btn = egui::Button::new(
                                        RichText::new("⧉").size(11.0).color(theme::TEXT_DIM),
                                    )
                                    .frame(false);
                                    if ui.add(btn).on_hover_text("копировать").clicked() {
                                        *copy = Some(e.body.clone());
                                    }
                                },
                            );
                        });
                        ui.label(
                            RichText::new(&e.body)
                                .color(theme::TEXT)
                                .size(13.0)
                                .family(FontFamily::Monospace),
                        );
                    });
                });
            });
        ui.add_space(2.0);
    }

    // ─────────────────────────── досье ───────────────────────────

    fn draw_dossier(&mut self, ui: &mut egui::Ui) {
        // Заголовок
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("┌── СИСТЕМНОЕ ДОСЬЕ ──┐")
                    .color(theme::ACCENT)
                    .size(13.0)
                    .strong()
                    .family(FontFamily::Monospace),
            );
            if self.persona_dirty {
                ui.label(
                    RichText::new("[ ИЗМЕНЕНО ]")
                        .color(theme::ACCENT_USER)
                        .size(11.0)
                        .family(FontFamily::Monospace),
                );
            }
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                if ui.button("[СОХР]").clicked() {
                    self.save_persona();
                }
                if ui.button("[УЛУЧ]").clicked() {
                    let _ = self.cmd_tx.send(Cmd::Improve(None));
                    self.busy = BusyKind::Dossier;
                    self.status = "переписываю досье…".into();
                }
                if ui.button("[ОТКАТ]").clicked() {
                    match self.soul.rollback(None) {
                        Ok(p) => {
                            self.push_sys(&format!("откат на {}", p.display()));
                            self.refresh_persona();
                        }
                        Err(e) => self.push_err(&e.to_string()),
                    }
                }
                if ui.button("[СТАНД]").clicked() {
                    match self.soul.restore_default() {
                        Ok(()) => {
                            self.push_sys("эталон восстановлен");
                            self.refresh_persona();
                        }
                        Err(e) => self.push_err(&e.to_string()),
                    }
                }
            });
        });

        ui.separator();

        // Редактор досье — tech-стиль
        let resp = ui.add(
            TextEdit::multiline(&mut self.persona_text)
                .desired_rows(28)
                .desired_width(f32::INFINITY)
                .code_editor()
                .margin(egui::vec2(8.0, 6.0))
                .font(egui::FontId::monospace(12.0)),
        );
        if resp.changed() {
            self.persona_dirty = true;
        }

        ui.separator();
        ui.label(
            RichText::new(format!(
                "└── {} симв. · версий: {} ──┘",
                self.persona_text.chars().count(),
                self.soul.versions().len(),
            ))
            .color(theme::TEXT_DIM)
            .size(11.0)
            .family(FontFamily::Monospace),
        );

        ui.separator();

        // ── Досье людей вокруг Носителя ──
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("├── ДОСЬЕ ЛЮДЕЙ ──┐")
                    .color(theme::ACCENT_USER)
                    .size(12.0)
                    .strong()
                    .family(FontFamily::Monospace),
            );
            if ui.button("[+ ДОБАВИТЬ]").clicked() {
                self.dossier_people.push(DossierPerson {
                    name: String::new(),
                    role: String::new(),
                    character: String::new(),
                    loyalty: String::new(),
                    skills: String::new(),
                    weaknesses: String::new(),
                    relations: String::new(),
                });
                self.save_dossier();
            }
        });

        egui::ScrollArea::vertical()
            .max_height(250.0)
            .show(ui, |ui| {
                let len = self.dossier_people.len();
                for i in (0..len).rev() {
                    let is_editing = self.dossier_edit_idx == Some(i);
                    let name = self.dossier_people[i].name.clone();
                    let role = self.dossier_people[i].role.clone();
                    let character = self.dossier_people[i].character.clone();
                    let loyalty = self.dossier_people[i].loyalty.clone();
                    let skills = self.dossier_people[i].skills.clone();
                    let weaknesses = self.dossier_people[i].weaknesses.clone();
                    let relations = self.dossier_people[i].relations.clone();

                    // Заголовок карточки — кликабельный
                    let card = egui::Frame::default()
                        .fill(if is_editing { theme::CARD } else { theme::PANEL })
                        .corner_radius(egui::CornerRadius::same(4))
                        .stroke(egui::Stroke::new(1.5, if is_editing { theme::ACCENT } else { theme::BORDER }))
                        .inner_margin(egui::vec2(8.0, 6.0));

                    card.show(ui, |ui| {
                        ui.horizontal(|ui| {
                            ui.label(
                                RichText::new("👤")
                                    .size(14.0)
                                    .color(if is_editing { theme::ACCENT } else { theme::ACCENT_USER }),
                            );
                            let label = if name.is_empty() {
                                format!("[{}] новый", i + 1)
                            } else {
                                format!("[{}] {}", i + 1, name)
                            };
                            if ui
                                .selectable_label(is_editing, RichText::new(&label).size(11.0).strong().color(theme::TEXT).family(FontFamily::Monospace))
                                .clicked()
                            {
                                self.dossier_edit_idx = if is_editing { None } else { Some(i) };
                            }
                            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                                if ui.button("✕").clicked() {
                                    self.dossier_people.remove(i);
                                    self.save_dossier();
                                    if self.dossier_edit_idx >= Some(i) {
                                        self.dossier_edit_idx = None;
                                    }
                                }
                            });
                        });

                        // Поля просмотра/редактирования
                        if is_editing {
                            // Режим редактирования
                            ui.add_space(4.0);
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Роль:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].role).font(egui::FontId::monospace(9.0)));
                            });
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Характер:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].character).font(egui::FontId::monospace(9.0)));
                            });
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Лояльность:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].loyalty).font(egui::FontId::monospace(9.0)));
                            });
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Навыки:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].skills).font(egui::FontId::monospace(9.0)));
                            });
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Слабости:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].weaknesses).font(egui::FontId::monospace(9.0)));
                            });
                            ui.horizontal(|ui| {
                                ui.label(RichText::new("Отношения:").size(9.0).color(theme::TEXT_DIM));
                                ui.add_sized([180.0, 20.0], TextEdit::singleline(&mut self.dossier_people[i].relations).font(egui::FontId::monospace(9.0)));
                            });
                            ui.add_space(2.0);
                            if ui.button("[ОТПРАВИТЬ РАЕ]").clicked() {
                                let p = &self.dossier_people[i];
                                let query = format!(
                                    "ДОСЬЕ: {}\nРоль: {}\nХарактер: {}\nЛояльность: {}\nНавыки: {}\nСлабости: {}\nОтношения: {}",
                                    p.name, p.role, p.character, p.loyalty, p.skills, p.weaknesses, p.relations
                                );
                                self.input = query;
                                self.tab = Tab::Chat;
                                self.dossier_edit_idx = None;
                            }
                        } else {
                            // Режим просмотра — свёрнутый
                            if !role.is_empty() {
                                ui.label(RichText::new(format!("  Роль: {}", role)).size(9.0).color(theme::TEXT_DIM).family(FontFamily::Monospace));
                            }
                            if !character.is_empty() {
                                ui.label(RichText::new(format!("  Характер: {}", character)).size(9.0).color(theme::TEXT_DIM).family(FontFamily::Monospace));
                            }
                            if !loyalty.is_empty() {
                                ui.label(RichText::new(format!("  Лояльность: {}", loyalty)).size(9.0).color(theme::TEXT_DIM).family(FontFamily::Monospace));
                            }
                        }
                    });
                    ui.add_space(4.0);
                }
                if self.dossier_people.is_empty() {
                    ui.label(
                        RichText::new("  [ нет записей — добавь первого ]")
                            .color(theme::TEXT_DIM)
                            .size(10.0)
                            .family(FontFamily::Monospace),
                    );
                }
            });

        ui.label(
            RichText::new(&format!("└── людей: {} ──┘", self.dossier_people.len()))
                .color(theme::TEXT_DIM)
                .size(11.0)
                .family(FontFamily::Monospace),
        );
    }

    // ─────────────────────────── конвертер ПМ-модулей ───────────────────────────

    fn draw_converter(&mut self, ui: &mut egui::Ui) {
        // Заголовок
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("┌── КОНВЕРТЕР ПМ-МОДУЛЕЙ ──┐")
                    .color(theme::ACCENT)
                    .size(13.0)
                    .strong()
                    .family(FontFamily::Monospace),
            );
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                if ui.button("[ОТПРАВИТЬ РАЕ]").clicked() {
                    let query = format!(
                        "КОНВЕРТЕР ПМ-МОДУЛЕЙ: рассчитай создание модуля «{}».\n\
                         Стоимость в ПМ: {} · Компоненты: {}\n\
                         Примечания: {}",
                        self.converter_item_name,
                        self.converter_pm_cost,
                        self.converter_components,
                        self.converter_notes
                    );
                    self.input = query;
                    self.tab = Tab::Chat;
                }
            });
        });

        ui.separator();

        // Основная информация
        ui.vertical(|ui| {
            // Название модуля
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Модуль:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [300.0, 28.0],
                    TextEdit::singleline(&mut self.converter_item_name)
                        .font(egui::FontId::monospace(12.0)),
                );
            });

            // Стоимость в ПМ
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Стоимость ПМ:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [300.0, 28.0],
                    TextEdit::singleline(&mut self.converter_pm_cost)
                        .hint_text(RichText::new("напр. 5000").color(theme::TEXT_DIM))
                        .font(egui::FontId::monospace(12.0)),
                );
            });

            // Компоненты
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Компоненты:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [300.0, 60.0],
                    TextEdit::multiline(&mut self.converter_components)
                        .hint_text(RichText::new("ядеро, кристаллы, платы...").color(theme::TEXT_DIM))
                        .desired_rows(3)
                        .font(egui::FontId::monospace(11.0)),
                );
            });

            // Примечания
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Примечания:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [300.0, 40.0],
                    TextEdit::multiline(&mut self.converter_notes)
                        .hint_text(RichText::new("совместимость, этапы, тесты...").color(theme::TEXT_DIM))
                        .desired_rows(2)
                        .font(egui::FontId::monospace(11.0)),
                );
            });
        });

        ui.separator();

        // Поле ввода запроса
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("Запрос к Рае:").size(11.0).color(theme::TEXT_DIM),
            );
            let edit = TextEdit::singleline(&mut self.converter_input)
                .hint_text(RichText::new("описание модуля или запрос...").color(theme::TEXT_DIM))
                .font(egui::FontId::monospace(12.0))
                .desired_width(f32::INFINITY);
            let resp = ui.add(edit);
            if resp.has_focus() && ui.input(|i| i.key_pressed(egui::Key::Enter)) {
                self.tab = Tab::Chat;
                self.input = self.converter_input.clone();
            }
        });

        // Результат
        if !self.converter_output.is_empty() {
            ui.separator();
            ui.label(
                RichText::new("├── ОТВЕТ РАИ ──┐")
                    .color(theme::ACCENT_RAYA)
                    .size(11.0)
                    .family(FontFamily::Monospace),
            );
            ui.label(
                RichText::new(&self.converter_output)
                    .size(11.0)
                    .color(theme::TEXT)
                    .family(FontFamily::Monospace),
            );
        }

        ui.label(
            RichText::new("└──────────────────────┘")
                .color(theme::TEXT_DIM)
                .size(11.0)
                .family(FontFamily::Monospace),
        );
    }

    // ─────────────────────────── память ───────────────────────────

    fn draw_memory(&mut self, ui: &mut egui::Ui) {
        ui.horizontal(|ui| {
            ui.label(
                RichText::new("┌── ДОЛГОВРЕМЕННАЯ ПАМЯТЬ ──┐")
                    .color(theme::ACCENT)
                    .size(13.0)
                    .strong()
                    .family(FontFamily::Monospace),
            );
            if self.memory_dirty {
                ui.label(
                    RichText::new("[ ИЗМЕНЕНО ]")
                        .color(theme::ACCENT_USER)
                        .size(11.0)
                        .family(FontFamily::Monospace),
                );
            }
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                if ui.button("[СОХР]").clicked() {
                    self.save_memory();
                }
                if ui.button("[ОБНВ]").clicked() {
                    self.refresh_memory();
                }
            });
        });

        ui.horizontal(|ui| {
            let mut new_note = String::new();
            let w = (ui.available_width() - 110.0).max(80.0);
            ui.add_sized(
                [w, 28.0],
                TextEdit::singleline(&mut new_note)
                    .hint_text(RichText::new("новая заметка…").color(theme::TEXT_DIM))
                    .font(egui::FontId::monospace(12.0)),
            );
            if ui.button("[ДОБАВ]").clicked() && !new_note.trim().is_empty() {
                self.save_note(new_note.trim());
            }
        });

        ui.separator();

        let resp = ui.add(
            TextEdit::multiline(&mut self.memory_text)
                .desired_rows(24)
                .desired_width(f32::INFINITY)
                .code_editor()
                .margin(egui::vec2(8.0, 6.0))
                .font(egui::FontId::monospace(12.0)),
        );
        if resp.changed() {
            self.memory_dirty = true;
        }
    }

    // ─────────────────────────── настройки ───────────────────────────

    fn draw_settings(&mut self, ui: &mut egui::Ui) {
        let mut reconnect = false;

        ui.label(
            RichText::new("┌── НАСТРОЙКИ ПОДКЛЮЧЕНИЯ ──┐")
                .color(theme::ACCENT)
                .size(13.0)
                .strong()
                .family(FontFamily::Monospace),
        );
        ui.separator();

        // Секция: мозг
        ui.label(
            RichText::new("  [МОЗГ]")
                .size(12.0)
                .strong()
                .color(theme::ACCENT_RAYA)
                .family(FontFamily::Monospace),
        );
        ui.add_space(4.0);
        {
            let s = &mut self.settings;
            ui.horizontal(|ui| {
                if ui.selectable_label(s.mode == "browser", RichText::new("◉ DeepSeek (браузер)").size(11.0).color(theme::ACCENT_RAYA)).clicked() {
                    s.mode = "browser".to_string();
                }
                if ui.selectable_label(s.mode == "gemini", RichText::new("◉ Gemini (API)").size(11.0).color(theme::ACCENT_RAYA)).clicked() {
                    s.mode = "gemini".to_string();
                }
            });
            ui.label(
                RichText::new(if s.mode == "gemini" {
                    "  Gemini — быстрый ответ через Google API. Нужен аккаунт."
                } else {
                    "  DeepSeek — работает через твой Chrome. Бесплатно, но медленнее."
                })
                .size(9.0)
                .color(theme::TEXT_DIM)
                .family(FontFamily::Monospace),
            );
        }

        ui.separator();

        // Секция: браузер
        ui.label(
            RichText::new("  [БРАУЗЕР]")
                .size(12.0)
                .strong()
                .color(theme::ACCENT)
                .family(FontFamily::Monospace),
        );
        ui.add_space(4.0);
        egui::Grid::new("browser_grid")
            .num_columns(2)
            .spacing([12.0, 8.0])
            .show(ui, |ui| {
                let s = &mut self.settings;
                field(ui, "Attach:", &mut s.attach, "127.0.0.1:9222");
                field(ui, "Chrome:", &mut s.chrome, "google-chrome-stable");
                field(
                    ui,
                    "Профиль:",
                    &mut s.profile,
                    &BrainConfig::default_profile(),
                );
                field(ui, "Имя Носителя:", &mut s.name, "Носитель");
            });

        ui.separator();
        ui.label(
            RichText::new("  [ПРАВА ИНСТРУМЕНТОВ]")
                .size(12.0)
                .strong()
                .color(theme::ACCENT)
                .family(FontFamily::Monospace),
        );
        ui.checkbox(
            &mut self.settings.allow_shell,
            "Разрешить shell (команды bash)",
        );
        ui.checkbox(
            &mut self.settings.allow_self_edit,
            "Разрешить самоулучшение досье",
        );
        ui.checkbox(
            &mut self.settings.visible,
            "Показывать окно браузера (не headless)",
        );

        ui.separator();

        // ── Управление аккаунтами Gemini ──
        ui.label(
            RichText::new("  [УПРАВЛЕНИЕ АККАУНТАМИ]")
                .size(12.0)
                .strong()
                .color(theme::ACCENT)
                .family(FontFamily::Monospace),
        );
        ui.add_space(4.0);

        // Список аккаунтов с возможностью выбора
        let mut refresh_accounts = false;
        let selected_idx = self.edit_account_idx.unwrap_or(0);

        // Прокручиваемый список аккаунтов
        egui::ScrollArea::vertical()
            .max_height(200.0)
            .show(ui, |ui| {
                if self.account_list.is_empty() {
                    ui.label(
                        RichText::new("  [ нет аккаунтов ]")
                            .color(theme::TEXT_DIM)
                            .size(11.0)
                            .family(FontFamily::Monospace),
                    );
                } else {
                    for (i, acc) in self.account_list.iter().enumerate() {
                        let is_selected = i == selected_idx;
                        // Показываем статус квоты
                        let quota = self.account_quotas.get(i).and_then(|q| q.as_ref());
                        let (status_icon, status_color) = match quota {
                            Some(q) => match &q.status {
                                crate::ai::QuotaStatus::Ok => ("●", theme::ACCENT_RAYA),
                                crate::ai::QuotaStatus::Warning => ("⚠", theme::ACCENT_USER),
                                crate::ai::QuotaStatus::Exhausted => ("✗", theme::ACCENT_RED),
                            },
                            None => ("○", theme::TEXT_DIM),
                        };
                        let label = format!(
                            "  [{idx}] {name}  →  {model}  {icon}",
                            idx = i,
                            name = acc.name,
                            model = acc.model,
                            icon = status_icon,
                        );
                        if ui
                            .selectable_label(
                                is_selected,
                                RichText::new(label)
                                    .size(11.0)
                                    .color(if is_selected {
                                        theme::ACCENT
                                    } else {
                                        theme::TEXT
                                    }),
                            )
                            .clicked()
                        {
                            self.edit_account_idx = Some(i);
                        }
                        // Показываем информацию о квоте
                        if let Some(q) = quota {
                            let rpm_remaining: u32 = q.rpm_limit.min(15).saturating_sub(
                                q.rpm_limit.min(15).saturating_sub(15),
                            );
                            let rpd_remaining: u32 = q.rpd_limit.min(1000).saturating_sub(
                                q.rpd_limit.min(1000).saturating_sub(1000),
                            );
                            let info = format!(
                                "     токены: {} · RPM: {rpm}/15 · RPD: {rpd}/1000",
                                q.tokens_used_today,
                                rpm = rpm_remaining,
                                rpd = rpd_remaining,
                            );
                            ui.label(
                                RichText::new(info)
                                    .color(status_color)
                                    .size(10.0)
                                    .family(FontFamily::Monospace),
                            );
                        }
                    }
                }
            });

        // Кнопка обновления квот
        if ui.button("[ОБНОВИТЬ КВОТУ]").clicked() {
            let mut quotas = Vec::with_capacity(self.account_list.len());
            for acc in &self.account_list {
                if let Some(q) = self.accounts.get_quota_basic(&acc.name) {
                    quotas.push(Some(q));
                } else {
                    quotas.push(None);
                }
            }
            self.account_quotas = quotas;
        }

        ui.add_space(6.0);
        ui.separator();
        ui.add_space(4.0);

        // Поля редактирования выбранного аккаунта
        if let Some(idx) = self.edit_account_idx {
            if let Some(acc) = self.account_list.get(idx) {
                let acc_name = acc.name.clone();
                let acc_model = acc.model.clone();

                let mut edit_name = acc_name.clone();
                let mut edit_key = String::new();
                let mut edit_model = acc_model.clone();

                if let Ok(mgr) = crate::ai::AccountManager::open() {
                    if let Ok(key) = mgr.get_key(&acc_name) {
                        edit_key = format!("••••••••{}", &key[..4.min(key.len())]);
                    }
                }

                ui.horizontal(|ui| {
                    ui.label(
                        RichText::new("Имя:")
                            .size(11.0)
                            .color(theme::TEXT_DIM)
                            .family(FontFamily::Monospace),
                    );
                    ui.add_sized(
                        [180.0, 24.0],
                        TextEdit::singleline(&mut edit_name)
                            .font(egui::FontId::monospace(11.0)),
                    );
                });

                ui.horizontal(|ui| {
                    ui.label(
                        RichText::new("Ключ:")
                            .size(11.0)
                            .color(theme::TEXT_DIM)
                            .family(FontFamily::Monospace),
                    );
                    ui.add_sized(
                        [280.0, 24.0],
                        TextEdit::singleline(&mut edit_key)
                            .hint_text(
                                RichText::new("оставь пустым, чтобы не менять")
                                    .color(theme::TEXT_DIM),
                            )
                            .password(true)
                            .font(egui::FontId::monospace(11.0)),
                    );
                });

                ui.horizontal(|ui| {
                    ui.label(
                        RichText::new("Модель:")
                            .size(11.0)
                            .color(theme::TEXT_DIM)
                            .family(FontFamily::Monospace),
                    );
                    // Выпадающий список моделей
                    let mut selected_model = Some(&edit_model);
                    ui.horizontal(|ui| {
                        for model in crate::ai::gemini::ALL_MODELS {
                            if ui.selectable_label(
                                &edit_model == model,
                                RichText::new(*model).size(11.0),
                            ).clicked() {
                                edit_model = model.to_string();
                            }
                        }
                    });
                });

                ui.add_space(6.0);
                ui.horizontal(|ui| {
                    if ui.button("[СОХР]").clicked() {
                        if let Ok(mgr) = crate::ai::AccountManager::open() {
                            // Если ключ не пустой — обновляем, иначе используем старый
                            let key_to_save = if edit_key.len() > 5 && !edit_key.contains("•") {
                                edit_key.clone()
                            } else {
                                // Ключ не меняли — берём старый
                                if let Ok(old_key) = mgr.get_key(&acc_name) {
                                    old_key
                                } else {
                                    edit_key.clone()
                                }
                            };
                            if let Err(e) = mgr.edit(&acc_name, &edit_name, &key_to_save, &edit_model) {
                                self.push_err(&format!("не сохранить: {e}"));
                            } else {
                                refresh_accounts = true;
                                self.push_sys(&format!("аккаунт «{}» обновлён", edit_name));
                            }
                        }
                    }
                    if ui.button("[УДАЛ]").clicked() {
                        if let Ok(mgr) = crate::ai::AccountManager::open() {
                            if let Err(e) = mgr.remove(&acc_name) {
                                self.push_err(&format!("не удалить: {e}"));
                            } else {
                                refresh_accounts = true;
                                self.push_sys(&format!("аккаунт «{}» удалён", acc_name));
                            }
                        }
                    }
                    if ui.button("[НОВЫЙ]").clicked() {
                        self.edit_account_idx = None;
                        self.show_new_account_form = true;
                        self.account_list = self.accounts.list().unwrap_or_default();
                    }
                    if ui.button("[ВЫБРАТЬ]").clicked() {
                        self.settings.gemini_account = acc_name.clone();
                        self.push_sys(&format!("выбран аккаунт: {}", acc_name));
                    }
                });
            }
        } else if self.show_new_account_form {
            // Форма создания нового аккаунта
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Имя:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [180.0, 24.0],
                    TextEdit::singleline(&mut self.new_account_name)
                        .font(egui::FontId::monospace(11.0)),
                );
            });
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Ключ:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [280.0, 24.0],
                    TextEdit::singleline(&mut self.new_account_key)
                        .password(true)
                        .font(egui::FontId::monospace(11.0)),
                );
            });
            ui.horizontal(|ui| {
                ui.label(
                    RichText::new("Модель:").size(11.0).color(theme::TEXT_DIM),
                );
                ui.add_sized(
                    [280.0, 24.0],
                    TextEdit::singleline(&mut self.new_account_model)
                        .font(egui::FontId::monospace(11.0)),
                );
            });

            ui.add_space(6.0);
            ui.horizontal(|ui| {
                if ui.button("[СОЗДАТЬ]").clicked() {
                    if !self.new_account_name.is_empty() && !self.new_account_key.is_empty() {
                        if let Ok(mgr) = crate::ai::AccountManager::open() {
                            if let Err(e) = mgr.add(
                                &self.new_account_name,
                                &self.new_account_key,
                                Some(&self.new_account_model),
                            ) {
                                self.push_err(&format!("не создать: {e}"));
                            } else {
                                self.push_sys(&format!(
                                    "аккаунт «{}» создан",
                                    self.new_account_name
                                ));
                                // Очищаем форму и закрываем её
                                self.new_account_name.clear();
                                self.new_account_key.clear();
                                self.new_account_model = "gemini-2.0-flash".to_string();
                                self.show_new_account_form = false;
                                // Обновляем список аккаунтов
                                self.account_list = self.accounts.list().unwrap_or_default();
                                if !self.account_list.is_empty() {
                                    self.edit_account_idx = Some(self.account_list.len() - 1);
                                }
                            }
                        }
                    } else {
                        self.push_err("заполни имя и ключ");
                    }
                }
                if ui.button("[ОТМЕНА]").clicked() {
                    self.show_new_account_form = false;
                }
            });
        } else if self.account_list.is_empty() {
            // Нет аккаунтов — показываем кнопку создания
            if ui.button("[+ СОЗДАТЬ АККАУНТ]").clicked() {
                self.show_new_account_form = true;
            }
        } else {
            // Нет выбранного аккаунта — показываем подсказку
            ui.label(
                RichText::new("  [выберите аккаунт для редактирования]")
                    .color(theme::TEXT_DIM)
                    .size(11.0)
                    .family(FontFamily::Monospace),
            );
        }

        if refresh_accounts {
            self.account_list = self.accounts.list().unwrap_or_default();
            // После создания/удаления выбираем последний аккаунт
            if !self.account_list.is_empty() {
                self.edit_account_idx = Some(self.account_list.len() - 1);
            }
        }

        ui.separator();
        ui.horizontal(|ui| {
            if ui
                .button(
                    RichText::new("[ПЕРЕПОДКЛ]")
                        .color(theme::ACCENT)
                        .strong()
                        .family(FontFamily::Monospace),
                )
                .clicked()
            {
                reconnect = true;
            }
        });
        if reconnect {
            self.do_reconnect();
        }

        ui.add_space(14.0);
        ui.label(
            RichText::new(
                "После изменения attach-адреса нажмите «переподключиться».\n\
                  Убедитесь, что Chrome запущен с --remote-debugging-port=9222.",
            )
            .color(theme::TEXT_DIM)
            .size(11.0)
            .family(FontFamily::Monospace),
        );
    }
}

fn field(ui: &mut egui::Ui, label: &str, value: &mut String, hint: &str) {
    ui.label(
        RichText::new(label)
            .size(12.0)
            .color(theme::TEXT_DIM)
            .family(FontFamily::Monospace),
    );
    ui.add_sized(
        [280.0, 28.0],
        TextEdit::singleline(value)
            .hint_text(RichText::new(hint).color(theme::TEXT_DIM))
            .font(egui::FontId::monospace(12.0)),
    );
    ui.end_row();
}

// ═══════════════════════════════════════════════════════════════════════════
// Settings ↔ BrainConfig
// ═══════════════════════════════════════════════════════════════════════════

impl Settings {
    fn from_config(cfg: &BrainConfig, policy: &ToolPolicy, name: Option<&str>) -> Self {
        Self {
            attach: cfg
                .debugger_address
                .clone()
                .unwrap_or_else(|| "127.0.0.1:9222".into()),
            chrome: cfg.chrome_binary.clone().unwrap_or_default(),
            profile: cfg.profile_dir.clone(),
            visible: !cfg.headless,
            allow_shell: policy.allow_shell,
            allow_self_edit: policy.allow_self_edit,
            name: name.unwrap_or_default().to_string(),
            gemini_account: String::new(),
            gemini_key: String::new(),
            gemini_model: String::new(),
            mode: "browser".to_string(),
        }
    }

    fn build_config(&self) -> BrainConfig {
        BrainConfig {
            debugger_address: non_empty(&self.attach),
            chrome_binary: non_empty(&self.chrome),
            profile_dir: non_empty(&self.profile).unwrap_or_else(BrainConfig::default_profile),
            headless: !self.visible,
            ..BrainConfig::default()
        }
    }

    fn build_policy(&self) -> ToolPolicy {
        ToolPolicy {
            allow_shell: self.allow_shell,
            allow_self_edit: self.allow_self_edit,
        }
    }
}

fn non_empty(s: &str) -> Option<String> {
    let t = s.trim();
    if t.is_empty() {
        None
    } else {
        Some(t.to_string())
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// eframe::App
// ═══════════════════════════════════════════════════════════════════════════

impl eframe::App for App {
    fn logic(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        let events = self.drain_events();
        if self.busy.is_busy() {
            ctx.request_repaint_after(Duration::from_millis(200));
        } else if events {
            ctx.request_repaint();
        }
    }

    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        self.draw(ui);
    }

    fn on_exit(&mut self, _gl: Option<&eframe::glow::Context>) {
        let _ = self.cmd_tx.send(Cmd::Quit);
    }
}

// ═══════════════════════════════════════════════════════════════════════════
// Точка входа
// ═══════════════════════════════════════════════════════════════════════════

pub fn run(
    config: BrainConfig,
    policy: ToolPolicy,
    user_name: Option<String>,
) -> anyhow::Result<()> {
    let soul = Soul::open()?;

    let (cmd_tx, mut cmd_rx) = unbounded_channel::<Cmd>();
    let (ev_tx, ev_rx) = unbounded_channel::<AgentEvent>();

    let settings = Settings::from_config(&config, &policy, user_name.as_deref());

    // ─── фоновая задача мозга ───
    let runtime = tokio::runtime::Runtime::new()?;
    let cfg_initial = config.clone();
    let policy_initial = policy.clone();
    let soul_bg = soul.clone();
    let memory_bg = crate::ai::Memory::open().unwrap_or_else(|_| {
        crate::ai::Memory::open().expect("memory должен быть доступен")
    });
    let user_bg = user_name.clone();
    let ev_bg = ev_tx.clone();

    runtime.spawn(async move {
        let mut cfg = cfg_initial;
        let mut policy = policy_initial;
        let mut brain: Option<Engine> = None;
        let mut gemini_account = String::new();
        let mut gemini_key = String::new();
        let mut gemini_model = String::new();
        let mut mode = "browser".to_string();

        loop {
            let Some(cmd) = cmd_rx.recv().await else { break };

            match cmd {
                Cmd::Quit => break,

                Cmd::Ask(q) => {
                    if brain.is_none() {
                        if mode == "gemini" {
                            if !gemini_key.is_empty() {
                                brain = Some(Engine::Gemini(crate::ai::GeminiConfig {
                                    api_key: gemini_key.clone(),
                                    model: gemini_model.clone(),
                                    ..Default::default()
                                }));
                            } else if !gemini_account.is_empty() {
                                let accounts = match crate::ai::AccountManager::open() {
                                    Ok(a) => a,
                                    Err(e) => {
                                        let _ = ev_bg
                                            .send(AgentEvent::Failure(format!("аккаунты: {e}")));
                                        continue;
                                    }
                                };
                                match Engine::from_account(&accounts, &gemini_account).await {
                                    Ok(e) => brain = Some(e),
                                    Err(e) => {
                                        let _ = ev_bg
                                            .send(AgentEvent::Failure(format!("аккаунт: {e}")));
                                        continue;
                                    }
                                }
                            } else {
                                let _ = ev_bg.send(AgentEvent::Failure(
                                    "выбран Gemini, но нет ключа или аккаунта. Настрой в «настройки»."
                                        .into(),
                                ));
                                continue;
                            }
                        } else {
                            // mode == "browser"
                            match Brain::connect(cfg.clone()).await {
                                Ok(b) => brain = Some(Engine::Browser(b)),
                                Err(e) => {
                                    let _ = ev_bg
                                        .send(AgentEvent::Failure(format!("браузер: {e}")));
                                    continue;
                                }
                            }
                        }
                    }

                    let Some(e) = brain.as_ref() else {
                        let _ = ev_bg.send(AgentEvent::Failure(
                            "мозг не подключён. Откройте «настройки» и нажмите «переподключиться»."
                                .into(),
                        ));
                        continue;
                    };

                    if e.new_dialog().await.is_err() {
                        let _ = ev_bg.send(AgentEvent::Notice(format!(
                            "чат не найден, пробую снова: {q}"
                        )));
                    }
                    let registry = match Registry::new(soul_bg.clone(), policy.clone()) {
                        Ok(r) => r,
                        Err(e) => {
                            let _ = ev_bg.send(AgentEvent::Failure(e.to_string()));
                            continue;
                        }
                    };
                    let agent = Agent::new(e, &soul_bg, &memory_bg, &registry).with_user(user_bg.clone());
                    let tx = ev_bg.clone();
                    let _ = agent
                        .run(&q, move |ev| {
                            let _ = tx.send(ev);
                        })
                        .await;
                }

                Cmd::Improve(focus) => {
                    let Some(e) = brain.as_ref() else {
                        let _ = ev_bg.send(AgentEvent::Failure("мозг не подключён.".into()));
                        continue;
                    };
                    let registry = match Registry::new(soul_bg.clone(), policy.clone()) {
                        Ok(r) => r,
                        Err(e) => {
                            let _ = ev_bg.send(AgentEvent::Failure(e.to_string()));
                            continue;
                        }
                    };
                    let agent = Agent::new(e, &soul_bg, &memory_bg, &registry).with_user(user_bg.clone());
                    let tx = ev_bg.clone();
                    let _ = agent
                        .improve(focus.as_deref(), move |e| {
                            let _ = tx.send(e);
                        })
                        .await;
                }

                Cmd::Reset => {
                    if let Some(e) = brain.as_ref() {
                        let _ = ev_bg.send(AgentEvent::Notice(match e.new_dialog().await {
                            Ok(()) => "новый диалог начат".into(),
                            Err(e) => format!("новый диалог не открылся: {e}"),
                        }));
                    }
                }

                Cmd::Reconnect {
                    config: new_cfg,
                    policy: new_policy,
                    gemini_account: ga,
                    gemini_key: gk,
                    gemini_model: gm,
                    mode: m,
                } => {
                    let _ = ev_bg.send(AgentEvent::Notice("переподключение…".into()));
                    if let Some(e) = brain.take() {
                        e.shutdown().await;
                    }
                    cfg = *new_cfg;
                    policy = *new_policy;
                    gemini_account = ga;
                    gemini_key = gk;
                    gemini_model = gm;
                    // Сохраняем выбранный режим
                    if m == "gemini" && !gemini_key.is_empty() {
                        brain = Some(Engine::Gemini(crate::ai::GeminiConfig {
                            api_key: gemini_key.clone(),
                            model: gemini_model.clone(),
                            ..Default::default()
                        }));
                    } else if !gemini_account.is_empty() {
                        let accounts = match crate::ai::AccountManager::open() {
                            Ok(a) => a,
                            Err(e) => {
                                let _ = ev_bg.send(AgentEvent::Failure(format!("аккаунты: {e}")));
                                continue;
                            }
                        };
                        match Engine::from_account(&accounts, &gemini_account).await {
                            Ok(e) => brain = Some(e),
                            Err(e) => {
                                let _ = ev_bg.send(AgentEvent::Failure(format!("аккаунт: {e}")));
                                continue;
                            }
                        }
                    } else {
                        match Brain::connect(cfg.clone()).await {
                            Ok(b) => brain = Some(Engine::Browser(b)),
                            Err(e) => {
                                let _ = ev_bg.send(AgentEvent::Failure(format!("браузер: {e}")));
                                continue;
                            }
                        }
                    }
                }
            }
        }

        if let Some(e) = brain {
            e.shutdown().await;
        }
    });

    let native_options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([1180.0, 780.0])
            .with_min_inner_size([760.0, 480.0])
            .with_title("П.Е.Р.С.И.К. «ПРАЙМ» · Рая")
            .with_resizable(true),
        ..Default::default()
    };

    let ev_rx_for_app = ev_rx;
    let cmd_tx_for_creator = cmd_tx.clone();
    let soul_for_creator = soul.clone();
    let settings_for_creator = settings;

    let result = eframe::run_native(
        "persic-prime",
        native_options,
        Box::new(move |cc| {
            let font = FontData::from_static(CYRILLIC_FONT);
            cc.egui_ctx.add_font(FontInsert::new(
                "DejaVuSans",
                font,
                vec![
                    InsertFontFamily {
                        family: FontFamily::Proportional,
                        priority: FontPriority::Highest,
                    },
                    InsertFontFamily {
                        family: FontFamily::Monospace,
                        priority: FontPriority::Lowest,
                    },
                ],
            ));

            let mut visuals = egui::Visuals::dark();
            visuals.faint_bg_color = theme::BG;
            visuals.extreme_bg_color = theme::BG;
            visuals.code_bg_color = theme::PANEL;
            visuals.window_fill = theme::PANEL;
            visuals.panel_fill = theme::PANEL;
            visuals.selection.stroke = egui::Stroke::new(1.5, theme::ACCENT);
            visuals.widgets.noninteractive.bg_stroke =
                egui::Stroke::new(theme::BORDER_WIDTH, theme::CARD);
            visuals.widgets.inactive.bg_stroke =
                egui::Stroke::new(theme::BORDER_WIDTH, theme::CARD);
            visuals.widgets.hovered.bg_stroke = egui::Stroke::new(1.5, theme::ACCENT);
            visuals.widgets.active.bg_stroke = egui::Stroke::new(2.0, theme::ACCENT);
            visuals.widgets.open.bg_stroke =
                egui::Stroke::new(theme::BORDER_WIDTH, theme::ACCENT);
            cc.egui_ctx.set_visuals(visuals);

            let app = App::new(
                soul_for_creator,
                cmd_tx_for_creator,
                ev_rx_for_app,
                settings_for_creator,
            );
            Ok(Box::new(app))
        }),
    );

    runtime.shutdown_background();
    result.map_err(|e| anyhow::anyhow!("окно завершилось с ошибкой: {e}"))
}