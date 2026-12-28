pub mod accounts;
pub mod agent;
pub mod brain;
pub mod gemini;
pub mod memory;
pub mod persona;
pub mod soul;
pub mod tools;

pub use accounts::{Account, AccountManager};
pub use agent::{Agent, AgentEvent};
pub use brain::{diagnose, Brain, BrainConfig, DoctorReport};
pub use gemini::{
    check_quota, is_valid as gemini_is_valid, GeminiConfig, QuotaInfo, QuotaStatus,
};
pub use memory::{Memory, MemoryEntry};
pub use persona::build_injection;
pub use soul::{soul_dir, Soul};
pub use tools::{parse_tool_call, Registry, ToolCall, ToolOutcome, ToolPolicy};

use crate::error::PersicResult;

/// Абстракция «мозг» — работает и с DeepSeek (через браузер), и с Gemini API.
pub enum Engine {
    /// DeepSeek через браузер (WebDriver).
    Browser(Brain),
    /// Google Gemini API.
    Gemini(GeminiConfig),
}

impl Engine {
    /// Создаёт Gemini-движок из аккаунта менеджера.
    pub async fn from_account(
        accounts: &AccountManager,
        account_name: &str,
    ) -> PersicResult<Self> {
        let config = accounts.get_config(account_name).await?;
        Ok(Engine::Gemini(config))
    }

    /// Отправляет промпт и получает ответ.
    pub async fn ask(&self, question: &str, user_name: Option<&str>) -> PersicResult<String> {
        match self {
            Engine::Browser(brain) => brain.ask(question, user_name).await,
            Engine::Gemini(config) => {
                let prompt = build_injection(user_name, question, "");
                gemini::ask(config, &prompt).await
            }
        }
    }

    /// Начинает новый диалог (только для браузера).
    pub async fn new_dialog(&self) -> PersicResult<()> {
        match self {
            Engine::Browser(brain) => brain.new_dialog().await,
            Engine::Gemini(_) => Ok(()), // Gemini не хранит контекст
        }
    }

    /// Закрывает браузер (если используется).
    pub async fn shutdown(&self) {
        if let Engine::Browser(brain) = self {
            brain.shutdown().await;
        }
    }
}
