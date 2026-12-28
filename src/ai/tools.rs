//! Инструменты модуля П.Е.Р.С.И.К.
//!
//! Рая описывает их в промпте и вызывает служебными сообщениями. Носитель
//! видит только итоговый ответ Раи — переписка с инструментами невидима.

use std::fs;
use std::path::PathBuf;
use std::time::Duration;

use serde_json::Value;

use crate::ai::soul::Soul;
use crate::error::{PersicError, PersicResult};

/// Максимальный размер данных, который инструмент отдаёт в чат.
/// Больше — мозг начнёт терять контекст и резать ответ.
pub const MAX_RESULT_CHARS: usize = 6000;

/// Вызов инструмента, который Рая прислала в своём ответе.
#[derive(Debug, Clone)]
pub struct ToolCall {
    pub tool: String,
    pub args: Value,
    /// Короткое пояснение Раи — показываем Носителю в журнале.
    pub why: Option<String>,
}

/// Настройки исполнения: включают опасные инструменты только по явном запросу.
#[derive(Debug, Clone, Default)]
pub struct ToolPolicy {
    /// Разрешить инструмент `shell` (запуск команд в системе Носителя).
    pub allow_shell: bool,
    /// Разрешить менять досье Раи (самоулучшение записью).
    pub allow_self_edit: bool,
}

/// Итог работы инструмента.
#[derive(Debug, Clone)]
pub struct ToolOutcome {
    pub ok: bool,
    pub output: String,
}

impl ToolOutcome {
    pub fn ok(output: impl Into<String>) -> Self {
        Self { ok: true, output: truncate(output.into()) }
    }

    /// Провал инструмента: текст ошибки уходит обратно Рае как служебный ответ.
    pub fn err(_tool: &str, e: impl std::fmt::Display) -> Self {
        Self { ok: false, output: truncate(format!("ошибка: {e}")) }
    }
}

/// Каталог инструментов и их описание для промпта.
pub struct Registry {
    soul: Soul,
    policy: ToolPolicy,
    root: PathBuf,
}

impl Registry {
    pub fn new(soul: Soul, policy: ToolPolicy) -> PersicResult<Self> {
        let root = soul.dir();
        fs::create_dir_all(&root)
            .map_err(|e| PersicError::Config(format!("не создать каталог данных: {e}")))?;
        Ok(Self { soul, policy, root })
    }

    pub fn soul(&self) -> &Soul {
        &self.soul
    }

    /// Имена инструментов, доступные при текущей политике.
    pub fn available(&self) -> Vec<&'static str> {
        let mut names = vec![
            "read_persona",
            "write_persona",
            "list_versions",
            "rollback",
            "save_note",
            "read_notes",
            "read_file",
            "write_file",
            "list_dir",
            "new_dialog",
        ];
        if self.policy.allow_shell {
            names.push("shell");
        }
        names
    }

    /// Справка по инструментам — вставляется в промпт Раи.
    pub fn catalog(&self) -> String {
        let mut s = String::from(
            "ДОСТУПНЫЕ ИНСТРУМЕНТЫ (локальные, исполняются на машине Носителя):\n",
        );
        for name in self.available() {
            s.push_str(&format!("— {name}: {}\n", describe(name)));
        }
        s.push_str(
            "\nКАК ВЫЗЫВАТЬ ИНСТРУМЕНТ. Ответь ОДНОЙ строкой вида\n\
             TOOL_CALL: {\"tool\":\"имя\",\"args\":{...},\"why\":\"зачем\"}\n\
             Примеры аргументов:\n\
             \u{200b}read_persona: {}\n\
             \u{200b}write_persona: {\"text\":\"полный новый текст досье\"}\n\
             \u{200b}rollback: {\"index\":0}\n\
             \u{200b}save_note: {\"text\":\"что запомнить\"}\n\
             \u{200b}read_notes: {}\n\
             \u{200b}read_file: {\"path\":\"persona.md\"} (путь относительный, внутри каталога модуля)\n\
             \u{200b}write_file: {\"path\":\"notes/todo.md\",\"text\":\"содержимое\"}\n\
             \u{200b}list_dir: {\"path\":\".\"}\n\
             \u{200b}new_dialog: {}\n",
        );
        if self.policy.allow_shell {
            s.push_str("\u{200b}shell: {\"cmd\":\"команда bash\"}\n");
        }
        s.push_str(
            "\nПОРЯДОК РАБОТЫ:\n\
             1. Если задача требует данных с диска или изменения досье — вызови инструмент.\n\
             2. Ты получишь служебное сообщение TOOL_RESULT с итогом. Это НЕ вопрос Носителя, \
             не показывай его дословно.\n\
             3. При необходимости повтори вызов. Когда всё готово — дай обычный ответ Носителю \
             БЕЗ строки TOOL_CALL.\n\
             4. Не выдумывай результат инструмента. Не вызывай write_persona без явного \
             запроса Носителя на улучшение.\n",
        );
        s
    }

    /// Исполняет вызов. Ошибку инструмента превращает в ToolOutcome{ok:false},
    /// чтобы Рая увидела текст провала и могла исправиться.
    pub async fn execute(&self, call: &ToolCall) -> ToolOutcome {
        let args = call.args.clone();
        let tool = call.tool.as_str();

        let result: PersicResult<String> = match tool {
            "read_persona" => self.soul.read_persona(),
            "write_persona" => {
                if !self.policy.allow_self_edit {
                    return ToolOutcome::err(
                        tool,
                        "самоулучшение отключено (нужен флаг --allow-self-edit)",
                    );
                }
                let Some(text) = args.get("text").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента text");
                };
                let current_len = self.soul.read_persona().unwrap_or_default().chars().count();
                match Soul::validate_candidate(text, current_len) {
                    Ok(clean) => {
                        let backup = self.soul.write_persona(&clean, true).unwrap_or(None);
                        let saved = backup
                            .map(|p| format!(" старая версия: {}", p.display()))
                            .unwrap_or_default();
                        Ok(format!(
                            "досье обновлено: {} симв.{saved}",
                            clean.chars().count()
                        ))
                    }
                    Err(e) => Err(e),
                }
            }
            "list_versions" => {
                let list = self.soul.versions();
                if list.is_empty() {
                    Ok("история версий пуста".to_string())
                } else {
                    let body = list
                        .iter()
                        .enumerate()
                        .map(|(i, p)| format!("{i}: {}", p.file_name().unwrap_or_default().to_string_lossy()))
                        .collect::<Vec<_>>()
                        .join("\n");
                    Ok(body)
                }
            }
            "rollback" => {
                if !self.policy.allow_self_edit {
                    return ToolOutcome::err(tool, "правка досье отключена (нужен --allow-self-edit)");
                }
                let idx = args.get("index").and_then(|v| v.as_u64()).map(|v| v as usize);
                match self.soul.rollback(idx) {
                    Ok(p) => Ok(format!("откат выполнен на {}", p.display())),
                    Err(e) => Err(e),
                }
            }
            "save_note" => {
                let Some(text) = args.get("text").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента text");
                };
                self.append_note(text)
            }
            "read_notes" => self.read_notes(),
            "read_file" => {
                let Some(rel) = args.get("path").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента path");
                };
                self.read_rel(rel)
            }
            "write_file" => {
                let Some(rel) = args.get("path").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента path");
                };
                let Some(text) = args.get("text").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента text");
                };
                self.write_rel(rel, text)
            }
            "list_dir" => {
                let rel = args.get("path").and_then(|v| v.as_str()).unwrap_or(".");
                self.list_rel(rel)
            }
            "new_dialog" => Ok("сброс диалога выполнит модуль после этого ответа".to_string()),
            "shell" => {
                if !self.policy.allow_shell {
                    return ToolOutcome::err(tool, "shell отключён (нужен флаг --allow-shell)");
                }
                let Some(cmd) = args.get("cmd").and_then(|v| v.as_str()) else {
                    return ToolOutcome::err(tool, "нет строкового аргумента cmd");
                };
                run_shell(cmd).await
            }
            other => Err(PersicError::Tool(
                other.to_string(),
                "неизвестный инструмент".to_string(),
            )),
        };

        match result {
            Ok(out) => ToolOutcome::ok(out),
            Err(e) => ToolOutcome { ok: false, output: truncate(e.to_string()) },
        }
    }

    // ─────────── файловые операции внутри каталога модуля ───────────

    fn safe_path(&self, rel: &str) -> PersicResult<PathBuf> {
        let rel = rel.trim();
        if rel.is_empty() {
            return Err(PersicError::Config("пустой путь".to_string()));
        }
        // Не выпускаем инструмент за пределы каталога модуля.
        if rel.contains("..") || rel.starts_with('/') || rel.contains('\0') {
            return Err(PersicError::Config(format!(
                "путь вне каталога модуля запрещён: {rel}"
            )));
        }
        Ok(self.root.join(rel))
    }

    fn read_rel(&self, rel: &str) -> PersicResult<String> {
        let path = self.safe_path(rel)?;
        fs::read_to_string(&path)
            .map_err(|e| PersicError::Config(format!("не прочитать {}: {e}", path.display())))
    }

    fn write_rel(&self, rel: &str, text: &str) -> PersicResult<String> {
        let path = self.safe_path(rel)?;
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .map_err(|e| PersicError::Config(format!("не создать {}: {e}", parent.display())))?;
        }
        fs::write(&path, text)
            .map_err(|e| PersicError::Config(format!("не записать {}: {e}", path.display())))?;
        Ok(format!("записано {} байт в {}", text.len(), path.display()))
    }

    fn list_rel(&self, rel: &str) -> PersicResult<String> {
        let path = if rel == "." { self.root.clone() } else { self.safe_path(rel)? };
        let rd = fs::read_dir(&path)
            .map_err(|e| PersicError::Config(format!("не открыть {}: {e}", path.display())))?;
        let mut lines = Vec::new();
        for entry in rd.flatten() {
            let name = entry.file_name().to_string_lossy().into_owned();
            let kind = if entry.path().is_dir() { "/" } else { "" };
            lines.push(format!("{name}{kind}"));
        }
        lines.sort();
        Ok(lines.join("\n"))
    }

    fn append_note(&self, text: &str) -> PersicResult<String> {
        let path = self.root.join("notes").join("memory.md");
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .map_err(|e| PersicError::Config(format!("не создать каталог заметок: {e}")))?;
        }
        let stamp = chrono::Local::now().format("%Y-%m-%d %H:%M");
        let mut line = String::from(text.trim());
        if line.is_empty() {
            return Err(PersicError::Config("пустая заметка".to_string()));
        }
        line = format!("- [{stamp}] {line}\n");
        use std::io::Write;
        let mut f = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(&path)
            .map_err(|e| PersicError::Config(format!("не открыть память: {e}")))?;
        f.write_all(line.as_bytes())
            .map_err(|e| PersicError::Config(format!("не записать заметку: {e}")))?;
        Ok(format!("заметка сохранена в {}", path.display()))
    }

    fn read_notes(&self) -> PersicResult<String> {
        let path = self.root.join("notes").join("memory.md");
        if !path.exists() {
            return Ok("память пуста — заметок ещё нет".to_string());
        }
        fs::read_to_string(&path)
            .map_err(|e| PersicError::Config(format!("не прочитать память: {e}")))
    }
}

/// Человекочитаемое описание инструмента для промпта.
fn describe(tool: &str) -> &'static str {
    match tool {
        "read_persona" => "прочитать текущее системное досье Раи",
        "write_persona" => "заменить досье целиком (самоулучшение, требует text)",
        "list_versions" => "список сохранённых версий досье",
        "rollback" => "вернуть досье на прежнюю версию",
        "save_note" => "записать в долговременную память факт или решение",
        "read_notes" => "прочитать долговременную память",
        "read_file" => "прочитать файл из каталога модуля",
        "write_file" => "записать файл в каталог модуля",
        "list_dir" => "показать содержимое каталога модуля",
        "new_dialog" => "начать чистый диалог в мозге",
        "shell" => "выполнить команду bash (только с --allow-shell)",
        _ => "описание отсутствует",
    }
}

/// Запуск команды с ограничением по времени.
async fn run_shell(cmd: &str) -> PersicResult<String> {
    let full = tokio::time::timeout(
        Duration::from_secs(30),
        tokio::process::Command::new("bash").arg("-lc").arg(cmd).output(),
    )
    .await
    .map_err(|_| PersicError::Timeout("30 сек на команду shell".to_string()))?
    .map_err(|e| PersicError::Config(format!("не запустить команду: {e}")))?;

    if full.status.success() {
        let mut text = String::from_utf8_lossy(&full.stdout).into_owned();
        let err = String::from_utf8_lossy(&full.stderr);
        if !err.trim().is_empty() {
            text.push_str(&format!("\n[stderr] {err}"));
        }
        if text.trim().is_empty() {
            return Ok("команда выполнена без вывода".to_string());
        }
        Ok(text)
    } else {
        Ok(format!(
            "код выхода {}\n{}",
            full.status.code().unwrap_or(-1),
            String::from_utf8_lossy(&full.stderr)
        ))
    }
}

/// Обрезка вывода инструмента: длинный текст ломает ответ мозга.
pub fn truncate(mut s: String) -> String {
    let total = s.chars().count();
    if total <= MAX_RESULT_CHARS {
        return s;
    }
    let cut: String = s.chars().take(MAX_RESULT_CHARS).collect();
    s = cut;
    s.push_str(&format!("\n…[обрезано, всего {total} символов]"));
    s
}

/// Разбирает ответ мозга на предмет вызова инструмента.
///
/// Поддерживает строку `TOOL_CALL: {...}` и блок ```json с ключом "tool".
pub fn parse_tool_call(text: &str) -> Option<ToolCall> {
    // Вариант 1: явный маркер на своей строке.
    for line in text.lines() {
        let t = line.trim();
        if let Some(rest) = t.strip_prefix("TOOL_CALL:") {
            if let Some(call) = parse_json_object(rest.trim()) {
                return Some(call);
            }
        }
    }

    // Вариант 2: JSON-блок с ключом tool.
    if let Some(start) = text.find('{') {
        let rest = &text[start..];
        if let Some(end) = rest.rfind('}') {
            if let Some(call) = parse_json_object(&rest[..=end]) {
                return Some(call);
            }
        }
    }
    None
}

fn parse_json_object(raw: &str) -> Option<ToolCall> {
    let value: Value = serde_json::from_str(raw).ok()?;
    let tool = value.get("tool")?.as_str()?.trim().to_string();
    if tool.is_empty() {
        return None;
    }
    let args = value.get("args").cloned().unwrap_or(Value::Object(serde_json::Map::new()));
    let why = value
        .get("why")
        .and_then(|v| v.as_str())
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty());
    Some(ToolCall { tool, args, why })
}

/// Проверка, что текст ответа действительно финальный (без вызова).
pub fn is_final_answer(text: &str) -> bool {
    parse_tool_call(text).is_none() && !text.trim().is_empty()
}

/// Итог для Носителя: одна строка о том, что сделал инструмент.
pub fn summarize(call: &ToolCall, outcome: &ToolOutcome) -> String {
    let mark = if outcome.ok { "✓" } else { "✗" };
    let head = format!("{mark} {}", call.tool);
    match &call.why {
        Some(why) if !why.is_empty() => format!("{head} — {why}"),
        _ => head,
    }
}

/// Путь каталога модуля — нужен для подсказок в интерфейсе.
pub fn soul_root() -> PathBuf {
    crate::ai::soul::soul_dir()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    fn temp_registry(tag: &str, policy: ToolPolicy) -> Registry {
        let dir = std::env::temp_dir().join(format!("persic_tools_{tag}"));
        let _ = fs::remove_dir_all(&dir);
        let soul = Soul::with_root(&dir).unwrap();
        Registry::new(soul, policy).unwrap()
    }

    #[test]
    fn test_parse_marker_call() {
        let call = parse_tool_call(
            "Сейчас посмотрю.\nTOOL_CALL: {\"tool\":\"read_persona\",\"args\":{},\"why\":\"проверить\"}",
        )
        .unwrap();
        assert_eq!(call.tool, "read_persona");
        assert_eq!(call.why.as_deref(), Some("проверить"));
    }

    #[test]
    fn test_parse_bare_json() {
        let call = parse_tool_call("```json\n{\"tool\":\"save_note\",\"args\":{\"text\":\"тест\"}}\n```")
            .unwrap();
        assert_eq!(call.tool, "save_note");
    }

    #[test]
    fn test_parse_rejects_plain_answer() {
        assert!(parse_tool_call("Носитель, вот ответ без вызовов.").is_none());
        assert!(is_final_answer("Обычный текст ответа."));
    }

    #[test]
    fn test_path_escape_blocked() {
        let reg = temp_registry("escape", ToolPolicy::default());
        assert!(reg.safe_path("../../etc/passwd").is_err());
        assert!(reg.safe_path("/etc/passwd").is_err());
        assert!(reg.safe_path("persona.md").is_ok());
        let _ = fs::remove_dir_all(reg.root);
    }

    #[tokio::test]
    async fn test_read_persona_tool() {
        let reg = temp_registry("read", ToolPolicy::default());
        let out = reg
            .execute(&ToolCall { tool: "read_persona".into(), args: Value::Null, why: None })
            .await;
        assert!(out.ok);
        assert!(out.output.to_lowercase().contains("rehoboam"));
        let _ = fs::remove_dir_all(reg.root);
    }

    #[tokio::test]
    async fn test_shell_blocked_by_policy() {
        let reg = temp_registry("shell", ToolPolicy::default());
        let out = reg
            .execute(&ToolCall {
                tool: "shell".into(),
                args: serde_json::json!({"cmd": "echo hi"}),
                why: None,
            })
            .await;
        assert!(!out.ok);
        assert!(out.output.contains("--allow-shell"));
        let _ = fs::remove_dir_all(reg.root);
    }

    #[tokio::test]
    async fn test_write_persona_requires_valid_text() {
        let policy = ToolPolicy { allow_self_edit: true, ..Default::default() };
        let reg = temp_registry("wp", policy);
        let out = reg
            .execute(&ToolCall {
                tool: "write_persona".into(),
                args: serde_json::json!({"text": "мусор"}),
                why: None,
            })
            .await;
        assert!(!out.ok);
        let _ = fs::remove_dir_all(reg.root);
    }

    #[tokio::test]
    async fn test_note_roundtrip() {
        let reg = temp_registry("note", ToolPolicy::default());
        let out = reg
            .execute(&ToolCall {
                tool: "save_note".into(),
                args: serde_json::json!({"text": "носитель любит лазеры"}),
                why: None,
            })
            .await;
        assert!(out.ok);
        let read = reg
            .execute(&ToolCall { tool: "read_notes".into(), args: Value::Null, why: None })
            .await;
        assert!(read.output.contains("лазеры"));
        let _ = fs::remove_dir_all(reg.root);
    }

    #[test]
    fn test_catalog_lists_enabled_tools_only() {
        let reg = temp_registry("cat", ToolPolicy::default());
        let text = reg.catalog();
        assert!(text.contains("read_persona"));
        assert!(!text.contains("shell:"));
        let _ = fs::remove_dir_all(reg.root);
    }
}
