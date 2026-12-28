//! Душа модуля П.Е.Р.С.И.К. — живой промпт на диске.
//!
//! Промпт больше не «зашит» в код: он лежит в файле `persona.md`, который
//! Рая прикрепляет к сообщению как вложение. Файл можно править руками,
//! откатывать между версиями и поручать самой Рае улучшать себя.

use std::fs;
use std::path::{Path, PathBuf};

use chrono::Local;

use crate::ai::persona::PERSIC_PRIME_PERSONA;
use crate::error::{PersicError, PersicResult};

/// Имя основного файла промпта.
const PERSONA_FILE: &str = "persona.md";
/// Каталог исторических версий для откатов.
const HISTORY_DIR: &str = "history";

/// Корень данных модуля: `~/.persic_prime`.
pub fn soul_dir() -> PathBuf {
    let home = std::env::var("HOME")
        .or_else(|_| std::env::var("USERPROFILE"))
        .unwrap_or_else(|_| ".".to_string());
    PathBuf::from(home).join(".persic_prime")
}

/// Живой промпт Раи: файл на диске + история версий.
#[derive(Debug, Clone)]
pub struct Soul {
    root: PathBuf,
}

impl Soul {
    /// Открывает душу в стандартной директории, создавая её при необходимости.
    pub fn open() -> PersicResult<Self> {
        Self::with_root(soul_dir())
    }

    pub fn with_root(root: impl AsRef<Path>) -> PersicResult<Self> {
        let root = root.as_ref().to_path_buf();
        fs::create_dir_all(&root).map_err(|e| {
            PersicError::Config(format!("не создать каталог души {}: {e}", root.display()))
        })?;

        let this = Self { root };
        // При первом запуске разворачиваем эталонное досье из кода.
        if !this.persona_path().exists() {
            this.write_persona(PERSIC_PRIME_PERSONA, false)?;
            log::info!("[ДУША] создан файл промпта: {}", this.persona_path().display());
        }
        Ok(this)
    }

    /// Путь к файлу промпта — именно его Рая прикрепляет как вложение.
    pub fn persona_path(&self) -> PathBuf {
        self.root.join(PERSONA_FILE)
    }

    /// Каталог данных модуля.
    pub fn dir(&self) -> PathBuf {
        self.root.clone()
    }

    fn history_dir(&self) -> PathBuf {
        self.root.join(HISTORY_DIR)
    }

    /// Текущий текст промпта.
    pub fn read_persona(&self) -> PersicResult<String> {
        fs::read_to_string(self.persona_path())
            .map_err(|e| PersicError::Io(std::io::Error::new(e.kind(), e.to_string())))
    }

    /// Сохраняет новый промпт, предварительно спрятав старый в историю.
    ///
    /// Возвращает путь к сохранённой копии предыдущей версии (если она была).
    pub fn write_persona(&self, text: &str, keep_backup: bool) -> PersicResult<Option<PathBuf>> {
        let path = self.persona_path();
        let backup = if keep_backup && path.exists() {
            let stamp = Local::now().format("%Y%m%d-%H%M%S").to_string();
            let file = format!("persona-{stamp}.md");
            let dest = self.history_dir().join(&file);
            fs::create_dir_all(self.history_dir())
                .map_err(|e| PersicError::Config(format!("не создать историю: {e}")))?;
            fs::copy(&path, &dest)
                .map_err(|e| PersicError::Config(format!("не сохранить копию: {e}")))?;
            Some(dest)
        } else {
            None
        };

        fs::write(&path, text)
            .map_err(|e| PersicError::Config(format!("не записать {}: {e}", path.display())))?;
        Ok(backup)
    }

    /// Список сохранённых версий — новые в начале.
    pub fn versions(&self) -> Vec<PathBuf> {
        let dir = self.history_dir();
        let Ok(rd) = fs::read_dir(dir) else {
            return Vec::new();
        };
        let mut list: Vec<PathBuf> = rd
            .filter_map(|e| e.ok())
            .map(|e| e.path())
            .filter(|p| p.extension().and_then(|x| x.to_str()) == Some("md"))
            .collect();
        // Имена содержат штамп времени, обычная сортировка = сортировка по времени.
        list.sort();
        list.reverse();
        list
    }

    /// Откат на версию из истории. Если индекс не указан — на предыдущую.
    pub fn rollback(&self, index: Option<usize>) -> PersicResult<PathBuf> {
        let versions = self.versions();
        let Some(target) = versions.get(index.unwrap_or(0)) else {
            return Err(PersicError::Config(
                "история версий пуста — откатываться некуда".to_string(),
            ));
        };
        let text = fs::read_to_string(target)
            .map_err(|e| PersicError::Config(format!("не прочитать версию: {e}")))?;
        self.write_persona(&text, true)?;
        log::info!("[ДУША] откат на версию {}", target.display());
        Ok(target.clone())
    }

    /// Сброс на эталонное досье из исходников.
    pub fn restore_default(&self) -> PersicResult<()> {
        self.write_persona(PERSIC_PRIME_PERSONA, true)?;
        log::info!("[ДУША] восстановлено эталонное досье");
        Ok(())
    }

    /// Собирает текст, который Рая пишет в поле ввода, когда промпт
    /// уже прикреплён файлом.
    ///
    /// Файл несёт личность, поэтому в сообщении остаётся только указание
    /// прочитать вложение и сам вопрос — так чат не режет длинный текст.
    pub fn build_message_with_file(
        &self,
        user_name: Option<&str>,
        question: &str,
        memory_context: &str,
    ) -> PersicResult<String> {
        let mut msg = String::with_capacity(question.len() + 512);

        msg.push_str("Прикреплённый файл `persona.md` — моё системное досье. ");
        msg.push_str("Прочитай его и отвечай строго как описанная там личность.\n\n");

        match user_name {
            Some(name) if !name.trim().is_empty() => {
                msg.push_str(&format!("Носитель представился: {name}.\n"));
            }
            _ => {}
        }

        // Включаем память о Носителе.
        if !memory_context.is_empty() {
            msg.push_str(memory_context);
            msg.push_str("\n");
        }

        msg.push_str("ВОПРОС НОСИТЕЛЯ: ");
        msg.push_str(question.trim());
        msg.push_str("\n\nОтветь только текстом своего ответа, без префиксов вида «Рая:».");

        Ok(msg)
    }

    /// Промпт для самоулучшения: Рая просит мозг переписать её досье.
    ///
    /// Формулировка требует вернуть ТОЛЬКО новый текст, иначе в файл
    /// попадут рассуждения модели и всё сломается.
    pub fn build_self_improvement_prompt(current: &str, focus: Option<&str>) -> String {
        let mut p = String::with_capacity(current.len() + 1024);

        p.push_str(
            "Ты — инженер промптов, который дорабатывает системное досье ИИ-личности \
             «П.Е.Р.С.И.К. ПРАЙМ». Ниже приведён ТЕКУЩИЙ текст досье.\n\n",
        );
        p.push_str("<текущее_досье>\n");
        p.push_str(current.trim());
        p.push_str("\n</текущее_досье>\n\n");

        match focus {
            Some(f) if !f.trim().is_empty() => {
                p.push_str(&format!(
                    "Особое пожелание Носителя к новой версии: {}\n\n",
                    f.trim()
                ));
            }
            _ => {}
        }

        p.push_str(
            "ЗАДАЧА: улучши это досье, сохранив всю фактологию лора (HTI, АПМ-катастрофа, \
             Междумирец, Rehoboam, Лололошка, Ровоам Кэлхун, Конвертер ПМ, ЭМИ, Аллотерра) \
             и все разделы в квадратных скобках.\n\n\
             Что улучшать:\n\
             1. Убрать повторы и противоречия.\n\
             2. Сделать инструкции однозначными и проверяемыми.\n\
             3. Добавить правила, снижающие галлюцинации и удержание роли.\n\
             4. Сохранить объём: не длиннее 150% текущего и не короче 70%.\n\
             5. Язык — русский, формат — обычный текст с заголовками [В КАКИХ СКОБКАХ].\n\n\
             ВЕРНИ СТРОГО ОДНО: полный текст нового досье. Без вступлений, без пояснений, \
             без markdown-блоков ``` и без подписей вида «Вот улучшенная версия:».",
        );

        p
    }

    /// Проверяет, что ответ модели годится как новый промпт.
    ///
    /// Возвращает текст без мусора или ошибку — плохую версию не сохраняем.
    pub fn validate_candidate(raw: &str, current_len: usize) -> PersicResult<String> {
        let mut text = raw.trim().to_string();

        // Срезаем markdown-обёрку ```, если модель всё-таки ею воспользовалась.
        if text.starts_with("```") {
            if let Some(rest) = text.find('\n') {
                text = text[rest + 1..].to_string();
            }
            if let Some(idx) = text.rfind("```") {
                text.truncate(idx);
            }
            text = text.trim().to_string();
        }

        // Отрезаем типичные вступления-паразиты.
        for prefix in [
            "Вот улучшенная версия:",
            "Вот обновлённое досье:",
            "Конечно! Вот",
            "Новая версия досье:",
        ] {
            if text.starts_with(prefix) {
                text = text[prefix.len()..].trim_start().to_string();
            }
        }

        if text.chars().count() < 400 {
            return Err(PersicError::Inference(format!(
                "кандидат слишком короткий ({} симв.), отклонено",
                text.chars().count()
            )));
        }

        // Обязательные якоря лора — без них это не досье П.Е.Р.С.И.К.
        let lower = text.to_lowercase();
        for anchor in ["rehoboam", "лололошк", "п.е.р.с.и.к", "рай", "сияние", "чертог"] {
            if !lower.contains(anchor) {
                return Err(PersicError::Inference(format!(
                    "в кандидате пропал обязательный фрагмент лора: {anchor}"
                )));
            }
        }

        let new_len = text.chars().count();
        if current_len > 0 {
            let max = current_len * 3 / 2 + 200;
            let min = current_len * 7 / 10;
            if new_len > max {
                return Err(PersicError::Inference(format!(
                    "кандидат раздут: {new_len} симв. при лимите {max}"
                )));
            }
            if new_len < min {
                return Err(PersicError::Inference(format!(
                    "кандидат сжат слишком сильно: {new_len} симв. при минимуме {min}"
                )));
            }
        }

        Ok(text)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Изолированный的灵魂 в temp-каталоге — не трогаем домашнюю директорию.
    fn temp_soul(tag: &str) -> Soul {
        let dir = std::env::temp_dir().join(format!("persic_soul_test_{tag}"));
        let _ = fs::remove_dir_all(&dir);
        Soul::with_root(&dir).unwrap()
    }

    #[test]
    fn test_first_open_writes_default_persona() {
        let soul = temp_soul("first");
        assert!(soul.persona_path().exists());
        let text = soul.read_persona().unwrap();
        assert!(text.to_lowercase().contains("rehoboam"));
        let _ = fs::remove_dir_all(soul.root);
    }

    #[test]
    fn test_backup_and_rollback() {
        let soul = temp_soul("backup");
        let original = soul.read_persona().unwrap();

        // Кандидат должен проходить валидацию — делаем из эталона «почти тот же».
        let candidate = format!("{original}\n\n[ДОПОЛНЕНИЕ] Рая любит котов ещё сильнее.");
        soul.write_persona(&candidate, true).unwrap();

        assert_eq!(soul.versions().len(), 1);
        assert_eq!(soul.read_persona().unwrap(), candidate);

        soul.rollback(None).unwrap();
        assert_eq!(soul.read_persona().unwrap(), original);
        let _ = fs::remove_dir_all(soul.root);
    }

    #[test]
    fn test_validate_rejects_garbage() {
        assert!(Soul::validate_candidate("ок", 5000).is_err());
        assert!(Soul::validate_candidate("просто текст без лора, ".repeat(40).as_str(), 5000).is_err());
    }

    #[test]
    fn test_validate_strips_markdown_fence() {
        let base = PERSIC_PRIME_PERSONA.trim();
        let wrapped = format!("```text\nВот улучшенная версия:\n{base}\n```");
        let clean = Soul::validate_candidate(&wrapped, base.chars().count()).unwrap();
        assert!(clean.starts_with("ТЫ"));
        assert!(!clean.contains("```"));
    }

    #[test]
    fn test_validate_rejects_inflated() {
        let base = PERSIC_PRIME_PERSONA.trim();
        let huge = format!("{base}\n{}", "дополнение ".repeat(4000));
        assert!(Soul::validate_candidate(&huge, base.chars().count()).is_err());
    }

    #[test]
    fn test_message_with_file_keeps_question() {
        let soul = temp_soul("msg");
        let msg = soul
            .build_message_with_file(Some("Рома"), "Что такое ПМ?", "")
            .unwrap();
        assert!(msg.contains("persona.md"));
        assert!(msg.contains("ВОПРОС НОСИТЕЛЯ: Что такое ПМ?"));
        assert!(msg.contains("Рома"));
        let _ = fs::remove_dir_all(soul.root);
    }

    #[test]
    fn test_improvement_prompt_requires_clean_output() {
        let p = Soul::build_self_improvement_prompt("rehoboam лололошка", Some("будь теплее"));
        assert!(p.contains("будь теплее"));
        assert!(p.contains("ВЕРНИ СТРОГО ОДНО"));
    }
}
