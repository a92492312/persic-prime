//! Агентный цикл модуля П.Е.Р.С.И.К.
//!
//! Схема обмена:
//!   1. Носитель задаёт вопрос.
//!   2. Рая получает сообщение с прикреплённым досье `persona.md` и
//!      каталогом инструментов.
//!   3. Если ей нужны данные с диска или правка досье — она отвечает
//!      строкой `TOOL_CALL: {...}`.
//!   4. Модуль исполняет инструмент и возвращает Рае служебное сообщение
//!      `TOOL_RESULT: {...}`. Его Носитель не видит.
//!   5. Шаги 3–4 повторяются, пока Рая не выдаст обычный текстовый ответ.

use std::path::PathBuf;

use crate::ai::{Engine, Memory, Soul};
use crate::ai::tools::{self, Registry, ToolOutcome};
use crate::error::{PersicError, PersicResult};

/// Сколько раз Рая может подряд вызвать инструмент на один вопрос.
/// Защита от зацикливания, когда модель упорно просит один и тот же вызов.
pub const MAX_TOOL_STEPS: usize = 8;

/// События цикла — UI показывает их в журнале по мере работы.
#[derive(Debug, Clone)]
pub enum AgentEvent {
    /// Носитель что-то спросил.
    User(String),
    /// Рая думает (идёт обмен с мозгом).
    Thinking,
    /// Обнаружен вызов инструмента.
    ToolStarted {
        summary: String,
        tool: String,
    },
    /// Инструмент вернул управление.
    ToolFinished {
        tool: String,
        ok: bool,
        output: String,
    },
    /// Служебное сообщение отправлено обратно в мозг.
    ToolFedBack {
        tool: String,
    },
    /// Финальный ответ Раи — его видит Носитель.
    Answer(String),
    /// Что-то пошло не так, но цикл жив.
    Notice(String),
    /// Критический сбой обмена.
    Failure(String),
}

/// Связка «мозг + душа + инструменты» для обработки одного запроса.
pub struct Agent<'a> {
    engine: &'a Engine,
    soul: &'a Soul,
    memory: &'a Memory,
    tools: &'a Registry,
    user_name: Option<String>,
    max_steps: usize,
}

impl<'a> Agent<'a> {
    pub fn new(engine: &'a Engine, soul: &'a Soul, memory: &'a Memory, tools: &'a Registry) -> Self {
        Self {
            engine,
            soul,
            memory,
            tools,
            user_name: None,
            max_steps: MAX_TOOL_STEPS,
        }
    }

    pub fn with_user(mut self, name: Option<String>) -> Self {
        self.user_name = name;
        self
    }

    /// Первый текст, который уходит в мозг: указание прочитать вложение,
    /// вопрос Носителя и справка по инструментам.
    fn opening_message(&self, question: &str) -> PersicResult<String> {
        let memory_context = self.memory.get_context()?;
        let mut msg = self
            .soul
            .build_message_with_file(self.user_name.as_deref(), question, &memory_context)?;
        msg.push_str("\n\n");
        msg.push_str(&self.tools.catalog());
        Ok(msg)
    }

    /// Обрабатывает вопрос до финального ответа, сообщая о ходе через `emit`.
    pub async fn run<F>(
        &self,
        question: &str,
        mut emit: F,
    ) -> PersicResult<String>
    where
        F: FnMut(AgentEvent),
    {
        emit(AgentEvent::User(question.to_string()));

        let persona = self.soul.persona_path();
        // Вложение работает только с браузером (Gemini работает через API).
        let _attach: Option<PathBuf> = persona.exists().then_some(persona);

        let mut text = self.opening_message(question)?;

        let mut steps = 0usize;
        loop {
            emit(AgentEvent::Thinking);

            let reply = match self.engine.ask(&text, self.user_name.as_deref()).await {
                Ok(reply) => reply,
                Err(e) => {
                    emit(AgentEvent::Failure(e.to_string()));
                    return Err(e);
                }
            };

            let Some(call) = tools::parse_tool_call(&reply) else {
                // Вызова нет — это ответ Носителю.
                emit(AgentEvent::Answer(reply.clone()));
                return Ok(reply);
            };

            steps += 1;
            if steps > self.max_steps {
                emit(AgentEvent::Notice(format!(
                    "превышен лимит вызовов инструментов ({}) — останавливаюсь на этом ответе",
                    self.max_steps
                )));
                emit(AgentEvent::Answer(reply.clone()));
                return Ok(reply);
            }

            // «Новый диалог» исполняет сам модуль, а не файловые инструменты.
            if call.tool == "new_dialog" {
                match self.engine.new_dialog().await {
                    Ok(()) => emit(AgentEvent::Notice("новый диалог начат".to_string())),
                    Err(e) => emit(AgentEvent::Notice(format!(
                        "новый диалог не открылся: {e}"
                    ))),
                }
            }

            emit(AgentEvent::ToolStarted {
                summary: tools::summarize(&call, &ToolOutcome::ok("")),
                tool: call.tool.clone(),
            });

            let outcome = self.tools.execute(&call).await;
            emit(AgentEvent::ToolFinished {
                tool: call.tool.clone(),
                ok: outcome.ok,
                output: outcome.output.clone(),
            });

            text = service_message(&call.tool, outcome.ok, &outcome.output);
            emit(AgentEvent::ToolFedBack {
                tool: call.tool.clone(),
            });
        }
    }

    /// Улучшает досье: просит мозг переписать `persona.md` и сохраняет результат.
    ///
    /// Плохую версию (короткую, без якорей лора, раздутую) не сохраняем —
    /// `validate_candidate` отклонит её, и текущий промпт останется целым.
    pub async fn improve<F>(&self, focus: Option<&str>, mut emit: F) -> PersicResult<String>
    where
        F: FnMut(AgentEvent),
    {
        let current = self.soul.read_persona()?;
        let prompt = Soul::build_self_improvement_prompt(&current, focus);

        emit(AgentEvent::Thinking);
        let raw = self.engine.ask(&prompt, self.user_name.as_deref()).await?;

        match Soul::validate_candidate(&raw, current.chars().count()) {
            Ok(clean) => {
                let backup = self.soul.write_persona(&clean, true)?;
                let note = backup
                    .map(|p| format!("предыдущая версия: {}", p.display()))
                    .unwrap_or_else(|| "копия не потребовалась".to_string());
                emit(AgentEvent::Answer(format!(
                    "Досье улучшено: {} → {} симв. {note}",
                    current.chars().count(),
                    clean.chars().count()
                )));
                Ok(clean)
            }
            Err(e) => {
                emit(AgentEvent::Failure(format!(
                    "модель вернула неприемлемую версию, оставляю прежнее досье: {e}"
                )));
                Err(e)
            }
        }
    }

    /// Проверка перед запуском: каталог души и файл досье на месте.
    pub fn ensure_ready(&self) -> PersicResult<()> {
        if !self.soul.persona_path().exists() {
            return Err(PersicError::Config(format!(
                "нет файла досье {}",
                self.soul.persona_path().display()
            )));
        }
        Ok(())
    }
}

/// Служебное сообщение мозгу о результате инструмента.
///
/// Формулировка подчёркивает, что это НЕ вопрос Носителя, иначе модель
/// начинает отвечать на текст вывода вместо продолжения задачи.
fn service_message(tool: &str, ok: bool, output: &str) -> String {
    let status = if ok { "успех" } else { "ошибка" };
    format!(
        "TOOL_RESULT: {{\"tool\":\"{tool}\",\"ok\":{ok}}}\n\
         Итог исполнения ({status}):\n\
         {output}\n\n\
         Это служебный ответ инструмента, а не вопрос Носителя. Не показывай \
         его дословно. Продолжи задачу: при необходимости вызови следующий \
         инструмент одной строкой TOOL_CALL: {{...}}, либо дай финальный ответ \
         Носителю обычным текстом."
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_service_message_marks_internal() {
        let msg = service_message("read_persona", true, "текст досье");
        assert!(msg.contains("TOOL_RESULT"));
        assert!(msg.contains("не вопрос Носителя"));
        assert!(msg.contains("read_persona"));
    }

    #[test]
    fn test_service_message_keeps_error_output() {
        let msg = service_message("shell", false, "код выхода 1");
        assert!(msg.contains("\"ok\":false"));
        assert!(msg.contains("код выхода 1"));
    }
}
