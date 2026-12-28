//! Память Раи — сохраняет информацию о Носителе из разговоров.
//!
//! Файл `~/.persic_prime/memory.json` хранит список записей:
//! - имя (имя Носителя или "unknown")
//! - дата создания
//! - дата последнего использования
//! - текст записи (например, "Данил сегодня др")

use std::fs;
use std::path::PathBuf;

use chrono::Local;
use serde::{Deserialize, Serialize};

use crate::error::{PersicError, PersicResult};

/// Запись в памяти.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct MemoryEntry {
    /// Текст записи.
    pub text: String,
    /// Когда добавлена.
    pub created: String,
    /// Когда последний раз использована.
    pub last_used: String,
}

/// Память Раи — список записей о Носителе.
#[derive(Debug, Clone)]
pub struct Memory {
    /// Путь к файлу памяти.
    path: PathBuf,
}

impl Memory {
    /// Открывает память в стандартной директории.
    pub fn open() -> PersicResult<Self> {
        let home = std::env::var("HOME")
            .or_else(|_| std::env::var("USERPROFILE"))
            .unwrap_or_else(|_| ".".to_string());
        let root = PathBuf::from(home).join(".persic_prime");
        let path = root.join("memory.json");
        Ok(Self { path })
    }

    /// Загрузить все записи.
    pub fn load(&self) -> PersicResult<Vec<MemoryEntry>> {
        if !self.path.exists() {
            return Ok(Vec::new());
        }
        let text = fs::read_to_string(&self.path)
            .map_err(|e| PersicError::Config(format!("не прочитать память: {e}")))?;
        let entries: Vec<MemoryEntry> = serde_json::from_str(&text)
            .map_err(|e| PersicError::Config(format!("не распарсить память: {e}")))?;
        Ok(entries)
    }

    /// Сохранить все записи.
    fn save(&self, entries: &[MemoryEntry]) -> PersicResult<()> {
        // Создаём родительскую директорию, если её нет.
        if let Some(parent) = self.path.parent() {
            fs::create_dir_all(parent)
                .map_err(|e| PersicError::Config(format!("не создать каталог памяти: {e}")))?;
        }
        let text = serde_json::to_string_pretty(entries)
            .map_err(|e| PersicError::Config(format!("не сериализовать память: {e}")))?;
        fs::write(&self.path, text)
            .map_err(|e| PersicError::Config(format!("не записать память: {e}")))?;
        Ok(())
    }

    /// Добавить запись.
    pub fn add(&self, text: &str) -> PersicResult<()> {
        let mut entries = self.load()?;
        let now = Local::now().format("%Y-%m-%d %H:%M").to_string();
        entries.push(MemoryEntry {
            text: text.to_string(),
            created: now.clone(),
            last_used: now,
        });
        self.save(&entries)
    }

    /// Удалить запись по индексу.
    pub fn remove(&self, index: usize) -> PersicResult<()> {
        let mut entries = self.load()?;
        if index >= entries.len() {
            return Err(PersicError::Config(format!(
                "индекс {index} вне диапазона (всего записей: {})",
                entries.len()
            )));
        }
        entries.remove(index);
        self.save(&entries)
    }

    /// Получить текст всех записей для включения в промпт.
    pub fn get_context(&self) -> PersicResult<String> {
        let entries = self.load()?;
        if entries.is_empty() {
            return Ok(String::new());
        }
        let mut context = String::from("\n[ПАМЯТЬ О НОСИТЕЛЕ]\n");
        for entry in &entries {
            context.push_str(&format!("- {}\n", entry.text));
        }
        context.push_str("[/ПАМЯТЬ О НОСИТЕЛЕ]\n");
        Ok(context)
    }

    /// Получить список записей для отображения.
    pub fn list(&self) -> PersicResult<Vec<MemoryEntry>> {
        self.load()
    }

    /// Добавить запись автоматически (из разговора).
    pub fn auto_add(&self, text: &str) -> PersicResult<()> {
        // Проверяем, нет ли уже такой записи.
        let entries = self.load()?;
        for entry in &entries {
            if entry.text == text {
                // Обновляем last_used.
                let mut updated = entries;
                let now = Local::now().format("%Y-%m-%d %H:%M").to_string();
                if let Some(e) = updated.iter_mut().find(|e| e.text == text) {
                    e.last_used = now;
                }
                return self.save(&updated);
            }
        }
        // Записи нет — добавляем новую.
        self.add(text)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;

    fn temp_memory(tag: &str) -> Memory {
        let dir = std::env::temp_dir().join(format!("persic_memory_{tag}"));
        let _ = fs::remove_dir_all(&dir);
        let path = dir.join("memory.json");
        Memory { path }
    }

    #[test]
    fn test_add_and_load() {
        let mem = temp_memory("add");
        assert!(mem.load().unwrap().is_empty());

        mem.add("Данил сегодня др").unwrap();
        let entries = mem.load().unwrap();
        assert_eq!(entries.len(), 1);
        assert_eq!(entries[0].text, "Данил сегодня др");

        let _ = fs::remove_dir_all(mem.path.parent().unwrap());
    }

    #[test]
    fn test_remove() {
        let mem = temp_memory("rm");
        mem.add("запись 1").unwrap();
        mem.add("запись 2").unwrap();
        assert_eq!(mem.load().unwrap().len(), 2);

        mem.remove(0).unwrap();
        assert_eq!(mem.load().unwrap().len(), 1);
        assert_eq!(mem.load().unwrap()[0].text, "запись 2");

        let _ = fs::remove_dir_all(mem.path.parent().unwrap());
    }

    #[test]
    fn test_get_context() {
        let mem = temp_memory("ctx");
        mem.add("Данил сегодня др").unwrap();
        mem.add("Любит кошек").unwrap();

        let context = mem.get_context().unwrap();
        assert!(context.contains("[ПАМЯТЬ О НОСИТЕЛЕ]"));
        assert!(context.contains("Данил сегодня др"));
        assert!(context.contains("Любит кошек"));

        let _ = fs::remove_dir_all(mem.path.parent().unwrap());
    }

    #[test]
    fn test_empty_context() {
        let mem = temp_memory("empty");
        let context = mem.get_context().unwrap();
        assert!(context.is_empty());
        let _ = fs::remove_dir_all(mem.path.parent().unwrap());
    }
}
