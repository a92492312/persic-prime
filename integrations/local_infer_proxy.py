#!/usr/bin/env python3
"""Локальный OpenAI/Anthropic-совместимый мост на 127.0.0.1:10100.

Magnitude 0.3.48/0.3.53 не завершает запуск на этом Vulkan-устройстве
(замер RADV Carrizo зависает), поэтому запросы Райи и headroom-прокси
обслуживаются локальным Ollama (127.0.0.1:11434).
"""
import json
import os
import sys
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

OLLAMA = os.environ.get("RAYA_OLLAMA_URL", "http://127.0.0.1:11434").rstrip("/")
PORT = int(os.environ.get("RAYA_INFER_PORT", "10100"))
FAST_MODEL = os.environ.get("RAYA_INFER_FAST", "qwen2.5-coder:1.5b")
SMART_MODEL = os.environ.get("RAYA_INFER_SMART", "qwen2.5-coder:3b")


def ollama_json(path, payload=None, timeout=300):
    data = None if payload is None else json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(
        OLLAMA + path,
        data=data,
        headers={"Content-Type": "application/json"},
        method="GET" if data is None else "POST",
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return resp.status, resp.read()


def choose_model(requested, messages):
    try:
        available = {m["name"] for m in json.loads(ollama_json("/api/tags")[1])["models"]}
    except Exception:
        available = set()
    if isinstance(requested, str) and requested in available:
        return requested
    text = " ".join(str(m.get("content", "")) for m in messages or [])
    if len(text) > 1500 or any(
        k in text.lower() for k in ("```", "python", "c++", "ошибк", "архитектур", "рефактор")
    ):
        return SMART_MODEL if SMART_MODEL in available else (sorted(available)[0] if available else SMART_MODEL)
    return FAST_MODEL if FAST_MODEL in available else (sorted(available)[0] if available else FAST_MODEL)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        sys.stderr.write("[infer-proxy] " + (fmt % args) + "\n")

    def _send(self, code, body, content_type="application/json"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body, ensure_ascii=False).encode("utf-8")
        elif isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _body(self):
        length = int(self.headers.get("Content-Length") or 0)
        if not length:
            return {}
        try:
            return json.loads(self.rfile.read(length).decode("utf-8"))
        except Exception:
            return {}

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path == "/health":
            return self._send(200, {
                "service": "magnitude-acn",
                "version": "0.3.53-local-bridge",
                "state": {"activity": "Ready", "_tag": "Ready"},
                "rpcVersion": 31,
            })
        if path.endswith("/models"):
            try:
                tags = json.loads(ollama_json("/api/tags")[1])
                models = [{"id": m["name"], "object": "model", "owned_by": "ollama"} for m in tags.get("models", [])]
                return self._send(200, {"object": "list", "data": models})
            except Exception as e:
                return self._send(502, {"error": {"message": str(e)}})
        return self._send(200, {"status": "ok", "bridge": "raya->ollama"})

    def _gemini_messages(self, payload):
        msgs = []
        sys_inst = payload.get("systemInstruction")
        if isinstance(sys_inst, dict):
            parts = sys_inst.get("parts") or []
            text = "\n".join(p.get("text", "") for p in parts if isinstance(p, dict) and p.get("text"))
            if text:
                msgs.append({"role": "system", "content": text})
        elif isinstance(sys_inst, str) and sys_inst.strip():
            msgs.append({"role": "system", "content": sys_inst})
        for c in payload.get("contents") or []:
            if not isinstance(c, dict):
                continue
            role = "assistant" if c.get("role") == "model" else "user"
            parts = c.get("parts") or []
            text = "\n".join(p.get("text", "") for p in parts if isinstance(p, dict) and p.get("text"))
            if text:
                msgs.append({"role": role, "content": text})
        return msgs

    def do_POST(self):
        path = self.path.split("?", 1)[0]
        payload = self._body()
        if ":generateContent" in path or ":streamGenerateContent" in path:
            messages = self._gemini_messages(payload)
            gen = payload.get("generationConfig") or {}
            req = {
                "model": choose_model(None, messages),
                "messages": messages,
                "temperature": gen.get("temperature", payload.get("temperature", 0.7)),
                "max_tokens": gen.get("maxOutputTokens", 512),
            }
            try:
                _, body = ollama_json("/v1/chat/completions", req)
                out = json.loads(body)
                text = out["choices"][0]["message"]["content"]
                usage = out.get("usage") or {}
            except urllib.error.HTTPError as e:
                try:
                    err = json.loads(e.read().decode("utf-8", "replace"))
                except Exception:
                    err = {"message": str(e)}
                return self._send(e.code, {"error": err})
            except Exception as e:
                return self._send(502, {"error": {"code": 502, "message": str(e), "status": "UNAVAILABLE"}})
            return self._send(200, {
                "candidates": [{
                    "content": {"role": "model", "parts": [{"text": text}]},
                    "finishReason": "STOP",
                    "index": 0,
                }],
                "usageMetadata": {
                    "promptTokenCount": usage.get("prompt_tokens", 0),
                    "candidatesTokenCount": usage.get("completion_tokens", 0),
                    "totalTokenCount": usage.get("total_tokens", usage.get("prompt_tokens", 0) + usage.get("completion_tokens", 0)),
                },
                "modelVersion": req["model"],
            })
        if path.endswith("/chat/completions") and "anthropic" not in path:
            messages = payload.get("messages") or []
            payload["model"] = choose_model(payload.get("model"), messages)
            payload.pop("reasoning_effort", None)
            try:
                status, body = ollama_json("/v1/chat/completions", payload)
                return self._send(status, body, "text/event-stream" if payload.get("stream") else "application/json")
            except urllib.error.HTTPError as e:
                return self._send(e.code, e.read(), "application/json")
            except Exception as e:
                return self._send(502, {"error": {"message": str(e)}})

        if "anthropic" in path or path.endswith("/v1/messages"):
            system = payload.get("system") or ""
            if isinstance(system, list):
                system = "\n".join(p.get("text", "") for p in system if isinstance(p, dict))
            messages = ([{"role": "system", "content": system}] if system else []) + list(payload.get("messages") or [])
            for m in messages:
                if isinstance(m.get("content"), list):
                    m["content"] = "\n".join(
                        p.get("text", "") for p in m["content"] if isinstance(p, dict) and p.get("type") == "text"
                    )
            req = {
                "model": choose_model(payload.get("model"), messages),
                "messages": messages,
                "max_tokens": payload.get("max_tokens", 512),
                "temperature": payload.get("temperature", 0.7),
            }
            if payload.get("stream"):
                try:
                    status, body = ollama_json("/v1/chat/completions", {**req, "stream": True})
                except Exception as e:
                    return self._send(502, {"type": "error", "error": {"message": str(e)}})
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                for line in body.decode("utf-8", "replace").splitlines():
                    if not line.startswith("data: "):
                        continue
                    chunk = line[6:]
                    if chunk.strip() == "[DONE]":
                        self.wfile.write(b'data: {"type":"message_stop"}\n\n')
                        break
                    try:
                        delta = json.loads(chunk)["choices"][0]["delta"].get("content", "")
                    except Exception:
                        continue
                    if delta:
                        ev = {"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": delta}}
                        self.wfile.write(("data: " + json.dumps(ev) + "\n\n").encode("utf-8"))
                return
            try:
                _, body = ollama_json("/v1/chat/completions", req)
                out = json.loads(body)
                text = out["choices"][0]["message"]["content"]
                usage = out.get("usage") or {}
                return self._send(200, {
                    "id": out.get("id", "msg_local"),
                    "type": "message",
                    "role": "assistant",
                    "model": req["model"],
                    "content": [{"type": "text", "text": text}],
                    "stop_reason": "end_turn",
                    "stop_sequence": None,
                    "usage": {
                        "input_tokens": usage.get("prompt_tokens", 0),
                        "output_tokens": usage.get("completion_tokens", 0),
                    },
                })
            except Exception as e:
                return self._send(502, {"type": "error", "error": {"message": str(e)}})

        return self._send(404, {"error": {"message": "Not found: " + path}})


if __name__ == "__main__":
    server = ThreadingHTTPServer(("127.0.0.1", PORT), Handler)
    server.daemon_threads = True
    server.serve_forever()
