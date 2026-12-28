use thiserror::Error;

/// Единая система ошибок модуля П.Е.Р.С.И.К.
#[derive(Error, Debug)]
pub enum PersicError {
    /// Браузер не отвечает / не запущен chromedriver
    #[error("[BROWSER] Браузер недоступен: {0}")]
    Browser(String),

    /// Не удалось найти нужные элементы на странице чата
    #[error("[DOM] Элемент не найден на странице: {0}")]
    Element(String),

    /// Пользователь не авторизован на chat.deepseek.com
    #[error("[SESSION] Требуется вход в аккаунт DeepSeek в открытом окне браузера")]
    NoSession,

    /// Превышено время ожидания ответа от Раи
    #[error("[TIMEOUT] Носитель, я не дождалась ответа от ядра за {0}")]
    Timeout(String),

    #[error("[IO] Ошибка файловой системы: {0}")]
    Io(#[from] std::io::Error),

    #[error("[CONFIG] Ошибка конфигурации: {0}")]
    Config(String),

    /// Ответ мозга непригоден как текст промпта или нарушен протокол.
    #[error("[ИНФЕР] Ответ ядра непригоден: {0}")]
    Inference(String),

    /// Ошибка исполнения инструмента.
    #[error("[TOOL] Инструмент {0} завершился с ошибкой: {1}")]
    Tool(String, String),
}

pub type PersicResult<T> = Result<T, PersicError>;
