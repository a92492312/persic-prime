//! Терминал Носителя — TUI-интерфейс модуля П.Е.Р.С.И.К.
//!
//! Здесь нет сайта и сервера: обычный терминал. Слева идёт переписка,
//! справа — журнал инструментов, внизу строка ввода.
//!
//! Обмен с браузером долгий (секунды и десятки секунд), поэтому мозг живёт
//! в отдельной задаче tokio, а интерфейс общается с ней через каналы и не
//! подвисает во время ожидания ответа.

use std::time::Duration;

use crossterm::event::{Event, EventStream, KeyCode, KeyModifiers};
use futures::StreamExt;
use ratatui::layout::{Constraint, Direction, Layout};
use ratatui::style::{Color, Modifier, Style};
use ratatui::text::{Line, Span};
use ratatui::widgets::{Block, Borders, List, ListItem, Paragraph};
use ratatui::Frame;
use tokio::sync::mpsc::{unbounded_channel, UnboundedSender};

use crate::ai::{Agent, AgentEvent, Brain, BrainConfig, Engine, Memory, Registry, Soul, ToolPolicy};

/// Команды, которые интерфейс отправляет в задачу мозга.
enum Cmd {
    /// Обычный вопрос Носителя.
    Ask(String),
    /// Переработать досье с учётом пожелания.
    Improve(Option<String>),
    /// Начать чистый диалог в мозге.
    Reset,
    /// Переподключиться к чату.
    Reconnect,
    /// Свернуть интерфейс.
    Quit,
}

/// Одна запись переписки.
struct Entry {
    head: String,
    body: String,
    color: Color,
}

/// Состояние терминала.
pub struct App {
    entries: Vec<Entry>,
    journal: Vec<String>,
    input: String,
    history: Vec<String>,
    history_pos: usize,
    busy: bool,
    running: bool,
    status: String,
    soul: Soul,
}

impl App {
    fn new(soul: Soul) -> Self {
        let mut app = Self {
            entries: Vec::new(),
            journal: Vec::new(),
            input: String::new(),
            history: Vec::new(),
            history_pos: 0,
            busy: false,
            running: true,
            status: String::from("готов"),
            soul,
        };
        app.push(
            "П.Е.Р.С.И.К.",
            concat!(
                "Терминал Носителя. Мозг — настоящий браузер, без API-ключей.\n",
                "Досье живёт в файле, промпт уходит в чат вложением.\n",
                "/help — список команд."
            ),
            Color::Cyan,
        );
        app
    }

    fn push(&mut self, head: &str, body: &str, color: Color) {
        self.entries.push(Entry {
            head: head.to_string(),
            body: body.to_string(),
            color,
        });
    }

    fn note(&mut self, text: &str) {
        self.push("·", text, Color::DarkGray);
    }

    fn fail(&mut self, text: &str) {
        self.push("✗", text, Color::Red);
    }

    // ───────────────────────────── ввод ─────────────────────────────

    /// Обрабатывает нажатие клавиши. Возвращает true, если нужно перерисовать.
    fn on_key(&mut self, code: KeyCode, modifiers: KeyModifiers, tx: &UnboundedSender<Cmd>) -> bool {
        if modifiers.contains(KeyModifiers::CONTROL) && matches!(code, KeyCode::Char('c')) {
            self.running = false;
            let _ = tx.send(Cmd::Quit);
            return true;
        }

        // Ctrl+R — переподключиться к чату.
        if modifiers.contains(KeyModifiers::CONTROL) && matches!(code, KeyCode::Char('r')) {
            let _ = tx.send(Cmd::Reconnect);
            return true;
        }

        match code {
            KeyCode::Esc => {
                if self.input.is_empty() {
                    self.running = false;
                    let _ = tx.send(Cmd::Quit);
                } else {
                    self.input.clear();
                }
            }
            KeyCode::Char(c) => {
                self.input.push(c);
            }
            KeyCode::Backspace => {
                self.input.pop();
            }
            KeyCode::Enter => self.submit(tx),
            KeyCode::Up => {
                if self.history_pos > 0 {
                    self.history_pos -= 1;
                    self.input = self.history[self.history_pos].clone();
                }
            }
            KeyCode::Down => {
                if self.history_pos + 1 < self.history.len() {
                    self.history_pos += 1;
                    self.input = self.history[self.history_pos].clone();
                } else {
                    self.history_pos = self.history.len();
                    self.input.clear();
                }
            }
            _ => return false,
        }
        true
    }

    fn submit(&mut self, tx: &UnboundedSender<Cmd>) {
        let text = self.input.trim().to_string();
        self.input.clear();
        self.history_pos = self.history.len();
        if text.is_empty() {
            return;
        }
        self.history.push(text.clone());

        if let Some(rest) = text.strip_prefix('/') {
            self.command(rest, tx);
            return;
        }

        self.push("вы", &text, Color::Yellow);
        if tx.send(Cmd::Ask(text)).is_err() {
            self.fail("мозг недоступен — задача браузера завершилась");
            self.busy = false;
            return;
        }
        self.busy = true;
        self.status = String::from("Рая думает…");
    }

    /// Локальные и удалённые команды с косой чертой.
    fn command(&mut self, line: &str, tx: &UnboundedSender<Cmd>) {
        let mut parts = line.splitn(2, ' ');
        let head = parts.next().unwrap_or("").trim().to_lowercase();
        let rest = parts.next().map(|s| s.trim().to_string()).filter(|s| !s.is_empty());

        match head.as_str() {
            "help" | "?" => {
                self.push(
                    "команды",
                    concat!(
                        "/improve [пожелание] — переписать досье через мозг\n",
                        "/versions — сохранённые версии досье\n",
                        "/rollback [N] — вернуть версию N (по умолчанию предыдущую)\n",
                        "/restore — эталонное досье из исходников\n",
                        "/file — путь и превью текущего промпта\n",
                        "/note <текст> — запись в долговременную память\n",
                        "/memory — прочитать память\n",
                        "/accounts list — список аккаунтов Gemini\n",
                        "/accounts add <имя> <ключ> [модель] — добавить аккаунт\n",
                        "/accounts remove <имя> — удалить аккаунт\n",
                        "/reset — начать чистый диалог в мозге\n",
                        "/quit — выйти"
                    ),
                    Color::Cyan,
                );
            }
            "improve" => {
                let shown = rest
                    .as_ref()
                    .map(|f| format!(" с акцентом: {f}"))
                    .unwrap_or_default();
                if tx.send(Cmd::Improve(rest)).is_err() {
                    self.fail("мозг недоступен");
                    return;
                }
                self.note(&format!("улучшаю досье{shown}"));
                self.busy = true;
                self.status = String::from("переписываю досье…");
            }
            "reset" => {
                if tx.send(Cmd::Reset).is_err() {
                    self.fail("мозг недоступен");
                    return;
                }
                self.note("начинаю новый диалог");
            }
            "versions" => match self.soul.versions().is_empty() {
                true => self.note("история версий пуста"),
                false => {
                    let list = self
                        .soul
                        .versions()
                        .iter()
                        .enumerate()
                        .map(|(i, p)| format!("{i}: {}", p.file_name().unwrap_or_default().to_string_lossy()))
                        .collect::<Vec<_>>()
                        .join("\n");
                    self.push("версии", &list, Color::Cyan);
                }
            },
            "rollback" => {
                let idx = rest.as_deref().and_then(|s| s.parse::<usize>().ok());
                match self.soul.rollback(idx) {
                    Ok(p) => self.note(&format!("откат на {}", p.display())),
                    Err(e) => self.fail(&e.to_string()),
                }
            }
            "restore" => match self.soul.restore_default() {
                Ok(()) => self.note("восстановлено эталонное досье"),
                Err(e) => self.fail(&e.to_string()),
            },
            "file" => {
                let path = self.soul.persona_path();
                let text = self.soul.read_persona().unwrap_or_default();
                let preview: String = text.chars().take(600).collect();
                self.push(
                    "досье",
                    &format!("{} ({} симв.)\n\n{preview}…", path.display(), text.chars().count()),
                    Color::Cyan,
                );
            }
            "note" => {
                let Some(text) = rest else {
                    self.note("использование: /note <текст>");
                    return;
                };
                let path = self.soul.dir().join("notes").join("memory.md");
                use std::io::Write;
                let res = (|| -> std::io::Result<()> {
                    if let Some(parent) = path.parent() {
                        std::fs::create_dir_all(parent)?;
                    }
                    let stamp = chrono::Local::now().format("%Y-%m-%d %H:%M");
                    let mut f = std::fs::OpenOptions::new().create(true).append(true).open(&path)?;
                    f.write_all(format!("- [{stamp}] {text}\n").as_bytes())
                })();
                match res {
                    Ok(()) => self.note(&format!("записано в {}", path.display())),
                    Err(e) => self.fail(&format!("не записать заметку: {e}")),
                }
            }
            "memory" => {
                let path = self.soul.dir().join("notes").join("memory.md");
                match std::fs::read_to_string(&path) {
                    Ok(text) if !text.trim().is_empty() => self.push("память", &text, Color::Cyan),
                    Ok(_) => self.note("память пуста"),
                    Err(_) => self.note("память пуста"),
                }
            }
            "accounts" => {
                let sub = rest.as_deref().unwrap_or("");
                let parts: Vec<&str> = sub.splitn(3, ' ').collect();
                if parts.is_empty() {
                    self.note("использование: /accounts list|add|remove <имя> [ключ] [модель]");
                    return;
                }
                match parts[0] {
                    "list" => {
                        match crate::ai::AccountManager::open().and_then(|m| m.list()) {
                            Ok(list) if !list.is_empty() => {
                                let body: String = list
                                    .iter()
                                    .map(|a| format!("  {}  модель: {}", a.name, a.model))
                                    .collect::<Vec<_>>()
                                    .join("\n");
                                self.push("аккаунты", &body, Color::Cyan);
                            }
                            _ => self.note("аккаунтов нет"),
                        }
                    }
                    "add" => {
                        if parts.len() < 3 {
                            self.note("использование: /accounts add <имя> <ключ> [модель]");
                            return;
                        }
                        let name = parts[1];
                        let key = parts[2];
                        let model = parts.get(3).copied();
                        match crate::ai::AccountManager::open()
                            .and_then(|m| m.add(name, key, model))
                        {
                            Ok(()) => self.note(&format!("аккаунт «{name}» добавлен")),
                            Err(e) => self.fail(&e.to_string()),
                        }
                    }
                    "remove" => {
                        if parts.len() < 2 {
                            self.note("использование: /accounts remove <имя>");
                            return;
                        }
                        let name = parts[1];
                        match crate::ai::AccountManager::open().and_then(|m| m.remove(name)) {
                            Ok(()) => self.note(&format!("аккаунт «{name}» удалён")),
                            Err(e) => self.fail(&e.to_string()),
                        }
                    }
                    other => self.note(&format!("неизвестная подкоманда: /accounts {other}")),
                }
            }
            "quit" | "exit" | "q" => {
                self.running = false;
                let _ = tx.send(Cmd::Quit);
            }
            other => {
                self.note(&format!("неизвестная команда: /{other} — попробуйте /help"));
            }
        }
    }

    // ─────────────────────────── события мозга ───────────────────────────

    fn on_event(&mut self, ev: AgentEvent) {
        match ev {
            AgentEvent::User(_) => {}
            AgentEvent::Thinking => {
                self.status = String::from("Рая думает…");
            }
            AgentEvent::ToolStarted { summary, tool } => {
                let line = format!("→ {tool}");
                self.journal.push(line);
                self.status = format!("инструмент: {tool}");
                let _ = summary;
            }
            AgentEvent::ToolFinished { tool, ok, output } => {
                let mark = if ok { "✓" } else { "✗" };
                self.journal.push(format!("{mark} {tool}"));
                let head = if ok { "инструмент" } else { "инструмент (сбой)" };
                let color = if ok { Color::DarkGray } else { Color::Red };
                self.push(&format!("{head}:{tool}"), &output, color);
                self.status = format!("{tool} выполнен");
            }
            AgentEvent::ToolFedBack { tool } => {
                self.journal.push(format!("↩ {tool} → мозг"));
                self.status = String::from("Рая думает…");
            }
            AgentEvent::Answer(text) => {
                self.push("рая", &text, Color::Green);
                self.busy = false;
                self.status = String::from("готов");
            }
            AgentEvent::Notice(text) => {
                self.note(&text);
            }
            AgentEvent::Failure(text) => {
                self.fail(&text);
                self.busy = false;
                self.status = String::from("ошибка обмена");
            }
        }
    }

    // ───────────────────────────── отрисовка ─────────────────────────────

    fn draw(&self, frame: &mut Frame) {
        let area = frame.area();

        let outer = Layout::default()
            .direction(Direction::Vertical)
            .constraints([
                Constraint::Min(3),
                Constraint::Length(1),
                Constraint::Length(3),
            ])
            .split(area);

        let cols = Layout::default()
            .direction(Direction::Horizontal)
            .constraints([Constraint::Percentage(72), Constraint::Percentage(28)])
            .split(outer[0]);

        // Переписка.
        let width = cols[0].width.saturating_sub(2).max(20) as usize;
        let mut lines: Vec<Line> = Vec::new();
        for e in &self.entries {
            lines.extend(render_entry(e, width));
            lines.push(Line::from(""));
        }
        let visible = cols[0].height.saturating_sub(2) as usize;
        let scroll = lines.len().saturating_sub(visible);

        let chat = Paragraph::new(lines)
            .block(Block::default().borders(Borders::ALL).title(" П.Е.Р.С.И.К. «ПРАЙМ» "))
            .scroll((scroll as u16, 0));
        frame.render_widget(chat, cols[0]);

        // Журнал инструментов.
        let items: Vec<ListItem> = self
            .journal
            .iter()
            .rev()
            .take(200)
            .map(|l| ListItem::new(Line::from(Span::styled(l.clone(), Style::default().fg(Color::LightBlue)))))
            .collect();
        let journal = List::new(items).block(
            Block::default()
                .borders(Borders::ALL)
                .title(" инструменты "),
        );
        frame.render_widget(journal, cols[1]);

        // Строка состояния.
        let spinner = if self.busy { "⣾ " } else { "" };
        let status = Line::from(vec![
            Span::styled(
                format!(" {}{}", spinner, self.status),
                Style::default()
                    .fg(if self.busy { Color::Yellow } else { Color::DarkGray })
                    .add_modifier(Modifier::ITALIC),
            ),
            Span::raw("   "),
            Span::styled(
                format!("досье: {}", self.soul.persona_path().display()),
                Style::default().fg(Color::DarkGray),
            ),
        ]);
        frame.render_widget(Paragraph::new(status), outer[1]);

        // Строка ввода.
        let input = Paragraph::new(Line::from(vec![
            Span::styled("❯ ", Style::default().fg(Color::Green)),
            Span::raw(self.input.clone()),
        ]))
        .block(
            Block::default()
                .borders(Borders::ALL)
                .title(" вопрос Носителя (Esc — выйти) "),
        );
        frame.render_widget(input, outer[2]);
    }
}

/// Разбивает запись на строки с учётом ширины терминала.
fn render_entry(e: &Entry, width: usize) -> Vec<Line<'static>> {
    let style_head = Style::default().fg(e.color).add_modifier(Modifier::BOLD);
    let indent = " ".repeat(e.head.chars().count() + 1);
    let mut out = Vec::new();

    for raw in e.body.split('\n') {
        let avail = width.saturating_sub(indent.chars().count()).max(12);
        // wrap_words всегда возвращает хотя бы одну строку, пустая строка
        // текста остаётся пустой строкой вывода — отступы сохраняются.
        for (i, chunk) in wrap_words(raw, avail).iter().enumerate() {
            let prefix = if out.is_empty() && i == 0 {
                format!("{} ", e.head)
            } else {
                indent.clone()
            };
            out.push(Line::from(vec![
                Span::styled(prefix, style_head),
                Span::raw(chunk.clone()),
            ]));
        }
    }

    if out.is_empty() {
        out.push(Line::from(vec![
            Span::styled(format!("{} ", e.head), style_head),
        ]));
    }
    out
}

/// Перенос по словам; длинные слова режутся посимвольно.
fn wrap_words(text: &str, width: usize) -> Vec<String> {
    if text.trim().is_empty() {
        return vec![String::new()];
    }
    let width = width.max(1);
    let mut lines = Vec::new();
    let mut cur = String::new();

    for word in text.split_whitespace() {
        let mut w = word.to_string();
        while w.chars().count() > width {
            let head: String = w.chars().take(width).collect();
            let tail: String = w.chars().skip(width).collect();
            if !cur.is_empty() {
                lines.push(std::mem::take(&mut cur));
            }
            lines.push(head);
            w = tail;
        }

        let candidate = if cur.is_empty() {
            w.clone()
        } else {
            format!("{cur} {w}")
        };
        if candidate.chars().count() > width {
            lines.push(std::mem::take(&mut cur));
            cur = w;
        } else {
            cur = candidate;
        }
    }
    if !cur.is_empty() {
        lines.push(cur);
    }
    lines
}

/// Запускает терминал Носителя.
pub async fn run(
    config: BrainConfig,
    policy: ToolPolicy,
    user_name: Option<String>,
) -> anyhow::Result<()> {
    let soul = Soul::open()?;
    let memory = Memory::open()?;
    let app = App::new(soul.clone());

    let (cmd_tx, mut cmd_rx) = unbounded_channel::<Cmd>();
    let (ev_tx, mut ev_rx) = unbounded_channel::<AgentEvent>();

    // Задача мозга: обрабатывает команды по очереди.
    // Браузер запускается только при первом запросе — не при старте.
    let worker = tokio::spawn(async move {
        let mut brain_opt: Option<Brain> = None;
        let mut connected = false;

        let registry = match Registry::new(soul.clone(), policy.clone()) {
            Ok(r) => r,
            Err(e) => {
                let _ = ev_tx.send(AgentEvent::Failure(e.to_string()));
                return;
            }
        };

        while let Some(cmd) = cmd_rx.recv().await {
            match cmd {
                Cmd::Quit => break,
                Cmd::Ask(q) => {
                    // Если не подключено — пробуем запустить браузер.
                    if brain_opt.is_none() {
                        match Brain::connect(config.clone()).await {
                            Ok(brain) => {
                                brain_opt = Some(brain);
                            }
                            Err(e) => {
                                let _ = ev_tx.send(AgentEvent::Failure(format!(
                                    "не удалось подключить браузер: {e}"
                                )));
                                continue;
                            }
                        }
                    }

                    // Открываем новый диалог.
                    if let Some(ref mut brain) = brain_opt {
                        match brain.new_dialog().await {
                            Ok(()) => {
                                let engine = Engine::Browser(brain_opt.take().unwrap());
                                let agent = Agent::new(&engine, &soul, &memory, &registry).with_user(user_name.clone());
                                let tx = ev_tx.clone();
                                let _ = agent.run(&q, move |ev| {
                                    let _ = tx.send(ev);
                                }).await;
                                engine.shutdown().await;
                                connected = true;
                                continue;
                            }
                            Err(e) => {
                                let _ = ev_tx.send(AgentEvent::Notice(format!(
                                    "не удалось подключиться: {e} — попробуйте ещё раз"
                                )));
                                continue;
                            }
                        }
                    }
                }
                Cmd::Improve(focus) => {
                    if let Some(ref mut brain) = brain_opt {
                        let engine = Engine::Browser(brain_opt.take().unwrap());
                        let tx = ev_tx.clone();
                        let agent = Agent::new(&engine, &soul, &memory, &registry).with_user(user_name.clone());
                        let _ = agent.improve(focus.as_deref(), move |ev| {
                            let _ = tx.send(ev);
                        }).await;
                        engine.shutdown().await;
                    }
                }
                Cmd::Reset => {
                    if let Some(ref mut brain) = brain_opt {
                        match brain.new_dialog().await {
                            Ok(()) => {
                                let _ = ev_tx.send(AgentEvent::Notice("новый диалог начат".to_string()));
                            }
                            Err(e) => {
                                let _ = ev_tx.send(AgentEvent::Notice(format!("новый диалог не открылся: {e}")));
                            }
                        }
                    }
                }
                Cmd::Reconnect => {
                    // Принудительная переподключение.
                    if let Some(ref mut brain) = brain_opt {
                        match brain.new_dialog().await {
                            Ok(()) => {
                                let _ = ev_tx.send(AgentEvent::Notice("переподключено".to_string()));
                                connected = true;
                            }
                            Err(e) => {
                                let _ = ev_tx.send(AgentEvent::Notice(format!(
                                    "переподключение: {e} — попробуйте ещё раз"
                                )));
                            }
                        }
                    }
                }
            }
        }

        if let Some(brain) = brain_opt {
            brain.shutdown().await;
        }
    });

    // Включаем raw-mode и альтернативный экран.
    let mut terminal = ratatui::init();
    let mut keys = EventStream::new();
    let mut tick = tokio::time::interval(Duration::from_millis(300));
    let mut ui = app;
    let mut dirty = true;

    loop {
        if dirty {
            let _ = terminal.draw(|frame| ui.draw(frame));
            dirty = false;
        }

        tokio::select! {
            maybe_key = keys.next() => {
                if let Some(Ok(Event::Key(k))) = maybe_key {
                    if ui.on_key(k.code, k.modifiers, &cmd_tx) {
                        dirty = true;
                    }
                }
            }
            maybe_ev = ev_rx.recv() => {
                match maybe_ev {
                    Some(ev) => {
                        ui.on_event(ev);
                        dirty = true;
                    }
                    None => {
                        ui.fail("задача мозга завершилась, терминал закрывается");
                        break;
                    }
                }
            }
            _ = tick.tick(), if ui.busy => {
                dirty = true;
            }
        }

        if !ui.running {
            break;
        }
    }

    let _ = cmd_tx.send(Cmd::Quit);
    let _ = worker.await;
    ratatui::restore();
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn lines(text: &str, width: usize) -> Vec<String> {
        wrap_words(text, width)
    }

    #[test]
    fn test_wrap_keeps_width() {
        let out = lines("раз два три четыре пять шесть", 10);
        assert!(out.iter().all(|l| l.chars().count() <= 10), "{out:?}");
        assert_eq!(out, vec!["раз два", "три четыре", "пять шесть"]);
    }

    #[test]
    fn test_wrap_breaks_oversized_word() {
        let out = lines("абвгдежзиклмно", 5);
        assert!(out.iter().all(|l| l.chars().count() <= 5), "{out:?}");
        assert_eq!(out.concat(), "абвгдежзиклмно");
    }

    #[test]
    fn test_wrap_empty_line_is_preserved() {
        // Пустая строка не должна исчезать — иначе съедается абзац.
        assert_eq!(lines("", 40), vec![""]);
        assert_eq!(lines("   ", 40), vec![""]);
    }

    #[test]
    fn test_entry_renders_with_prefix_and_indent() {
        let e = Entry {
            head: "рая".to_string(),
            body: "первая строка\nвторая".to_string(),
            color: Color::Green,
        };
        let out = render_entry(&e, 60);
        assert_eq!(out.len(), 2);
        // Метка стоит только на первой строке, дальше — отступ.
        assert!(out[0].spans.first().unwrap().content.starts_with("рая"));
        assert!(out[1].spans.first().unwrap().content.starts_with(' '));
    }

    #[test]
    fn test_entry_wraps_long_paragraph() {
        let e = Entry {
            head: "вы".to_string(),
            body: "очень длинный вопрос который не влезет в узкую колонку терминала".to_string(),
            color: Color::Yellow,
        };
        let out = render_entry(&e, 20);
        assert!(out.len() > 3);
        for l in &out {
            let w: usize = l.spans.iter().map(|s| s.content.chars().count()).sum();
            assert!(w <= 20, "строка шире колонки: {w} → {l:?}");
        }
    }

    #[test]
    fn test_empty_entry_still_renders() {
        let e = Entry {
            head: "·".to_string(),
            body: String::new(),
            color: Color::White,
        };
        assert!(!render_entry(&e, 40).is_empty());
    }
}
