use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::io::{self, BufWriter, Stdout, Write};
use std::sync::{Arc, Mutex};

#[derive(Debug, Deserialize)]
pub struct RpcRequest {
    pub id: u64,
    pub method: String,
    #[serde(default)]
    pub params: Value,
}

#[derive(Debug, Serialize)]
pub struct RpcResponse {
    pub id: u64,
    pub ok: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub result: Option<Value>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub error: Option<String>,
}

#[derive(Debug, Serialize)]
pub struct ProgressEvent<'a> {
    pub event: &'static str,
    pub id: u64,
    pub stage: &'a str,
    pub percent: u32,
    pub done: u64,
    pub total: u64,
    pub message: &'a str,
}

#[derive(Debug, Serialize)]
pub struct LogEvent<'a> {
    pub event: &'static str,
    pub level: &'a str,
    pub message: &'a str,
}

#[derive(Clone)]
pub struct StdoutWriter {
    inner: Arc<Mutex<BufWriter<Stdout>>>,
}

impl StdoutWriter {
    pub fn new() -> Self {
        Self {
            inner: Arc::new(Mutex::new(BufWriter::new(io::stdout()))),
        }
    }

    pub fn send_json<T: Serialize>(&self, value: &T) {
        if let Ok(line) = serde_json::to_string(value) {
            if let Ok(mut guard) = self.inner.lock() {
                let _ = guard.write_all(line.as_bytes());
                let _ = guard.write_all(b"\n");
                let _ = guard.flush();
            }
        }
    }

    pub fn send_ok(&self, id: u64, result: Value) {
        self.send_json(&RpcResponse {
            id,
            ok: true,
            result: Some(result),
            error: None,
        });
    }

    pub fn send_err(&self, id: u64, err: impl ToString) {
        self.send_json(&RpcResponse {
            id,
            ok: false,
            result: None,
            error: Some(err.to_string()),
        });
    }

    pub fn send_progress(
        &self,
        id: u64,
        stage: &str,
        percent: u32,
        done: u64,
        total: u64,
        message: &str,
    ) {
        self.send_json(&ProgressEvent {
            event: "progress",
            id,
            stage,
            percent,
            done,
            total,
            message,
        });
    }

    pub fn send_log(&self, level: &str, message: &str) {
        self.send_json(&LogEvent {
            event: "log",
            level,
            message,
        });
    }
}
