//! Клиент Google Gemini API с поддержкой Cloudflare Worker и SOCKS5-прокси.

use reqwest::Client;
use serde::{Deserialize, Serialize};
use std::time::Duration;

use crate::error::{PersicError, PersicResult};

pub const DEFAULT_MODEL: &str = "gemini-3.5-flash-lite";
pub const ALL_MODELS: &[&str] = &[
    "gemini-3.5-flash-lite",
    "gemini-3.5-flash",
    "gemini-2.5-flash-lite",
    "gemini-2.5-pro",
];

#[derive(Debug, Clone)]
pub struct GeminiConfig {
    pub api_key: String,
    pub model: String,
    pub temperature: f32,
    pub max_tokens: u32,
    pub timeout_secs: u64,
    pub worker_url: String,
    pub proxy_url: String,
}

impl Default for GeminiConfig {
    fn default() -> Self {
        Self {
            api_key: String::new(),
            model: DEFAULT_MODEL.to_string(),
            temperature: 0.7,
            max_tokens: 4096,
            timeout_secs: 45,
            worker_url: "https://workers.dev".to_string(),
            proxy_url: "socks5h://127.0.0.1:1080".to_string(),
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub enum QuotaStatus {
    Ok,
    Warning,
    Exhausted,
}

#[derive(Debug, Clone)]
pub struct QuotaInfo {
    pub tokens_used_today: u64,
    pub rpm_limit: u32,
    pub rpd_limit: u32,
    pub status: QuotaStatus,
}

#[derive(Serialize)]
struct GeminiRequest {
    contents: Vec<Content>,
    #[serde(rename = "generationConfig", skip_serializing_if = "Option::is_none")]
    generation_config: Option<GenerationConfig>,
}

#[derive(Serialize)]
struct Content {
    role: String,
    parts: Vec<Part>,
}

#[derive(Serialize)]
struct Part {
    text: String,
}

#[derive(Serialize)]
struct GenerationConfig {
    temperature: f32,
    #[serde(rename = "maxOutputTokens")]
    max_output_tokens: u32,
}

#[derive(Deserialize)]
struct GeminiResponse {
    candidates: Option<Vec<Candidate>>,
    error: Option<GeminiError>,
}

#[derive(Deserialize)]
struct Candidate {
    content: Option<CandidateContent>,
}

#[derive(Deserialize)]
struct CandidateContent {
    parts: Option<Vec<CandidatePart>>,
}

#[derive(Deserialize)]
struct CandidatePart {
    text: Option<String>,
}

#[derive(Deserialize)]
struct GeminiError {
    message: Option<String>,
}

fn build_client(config: &GeminiConfig) -> PersicResult<Client> {
    let mut builder = Client::builder()
        .timeout(Duration::from_secs(config.timeout_secs))
        .connect_timeout(Duration::from_secs(10));

    let p = config.proxy_url.trim();
    if !p.is_empty() {
        let proxy = reqwest::Proxy::all(p)
            .map_err(|e| PersicError::Config(format!("неверный прокси {p}: {e}")))?;
        builder = builder.proxy(proxy);
    }

    builder
        .build()
        .map_err(|e| PersicError::Browser(format!("ошибка HTTP-клиента: {e}")))
}

pub async fn ask(config: &GeminiConfig, prompt: &str) -> PersicResult<String> {
    let key = config.api_key.trim();
    if key.is_empty() {
        return Err(PersicError::Config("API-ключ Gemini не задан".to_string()));
    }

    let model = if config.model.trim().is_empty() || config.model.contains("2.0") || config.model.contains("2.5") {
        DEFAULT_MODEL
    } else {
        config.model.trim()
    };

    let base = config.worker_url.trim().trim_end_matches('/');
    let url = if base.is_empty() {
        format!("https://googleapis.com{model}:generateContent?key={key}")
    } else {
        format!("{base}/v1beta/models/{model}:generateContent?key={key}")
    };

    // Ограничиваем промпт до 2200 символов, чтобы запрос проходил за 0.5 сек без таймаута
    let compact_prompt: String = prompt.chars().take(2200).collect();

    let body = GeminiRequest {
        contents: vec![Content {
            role: "user".to_string(),
            parts: vec![Part { text: compact_prompt }],
        }],
        generation_config: Some(GenerationConfig {
            temperature: config.temperature,
            max_output_tokens: config.max_tokens,
        }),
    };

    let client = build_client(config)?;
    let resp = client
        .post(&url)
        .json(&body)
        .send()
        .await
        .map_err(|e| PersicError::Browser(format!("сбой сети: {e}")))?;

    let status = resp.status();
    let parsed: GeminiResponse = resp
        .json()
        .await
        .map_err(|e| PersicError::Browser(format!("HTTP {status}: ошибка разбора JSON: {e}")))?;

    if let Some(err) = parsed.error {
        return Err(PersicError::Browser(format!(
            "Gemini API ({status}): {}",
            err.message.unwrap_or_else(|| "неизвестная ошибка".to_string())
        )));
    }

    let text = parsed
        .candidates
        .and_then(|mut c| c.pop())
        .and_then(|c| c.content)
        .and_then(|c| c.parts)
        .unwrap_or_default()
        .into_iter()
        .filter_map(|p| p.text)
        .collect::<Vec<_>>()
        .join("");

    if text.trim().is_empty() {
        return Err(PersicError::Browser("пустой ответ от Gemini".to_string()));
    }

    Ok(text.trim().to_string())
}

pub async fn is_valid(api_key: &str) -> bool {
    let cfg = GeminiConfig {
        api_key: api_key.to_string(),
        max_tokens: 8,
        timeout_secs: 15,
        ..Default::default()
    };
    ask(&cfg, "1").await.is_ok()
}

pub async fn check_quota(api_key: &str) -> QuotaInfo {
    let ok = is_valid(api_key).await;
    QuotaInfo {
        tokens_used_today: 0,
        rpm_limit: 15,
        rpd_limit: 1500,
        status: if ok { QuotaStatus::Ok } else { QuotaStatus::Warning },
    }
}
