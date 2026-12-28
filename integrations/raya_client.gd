# Пример для Godot 4 (GDScript)
extends Node

const RAYA_URL := "http://127.0.0.1:8765/v1/chat/completions"
const RAYA_PIN := "3826"

func ask_raya(text: String, callback: Callable) -> void:
	var http := HTTPRequest.new()
	add_child(http)
	http.request_completed.connect(func(_res, code, _h, body):
		http.queue_free()
		if code != 200:
			callback.call("Ошибка Райи: HTTP %d" % code)
			return
		var data = JSON.parse_string(body.get_string_from_utf8())
		callback.call(data["choices"][0]["message"]["content"])
	)
	var payload := JSON.stringify({
		"model": "raya-prime",
		"messages": [{"role": "user", "content": text}]
	})
	http.request(RAYA_URL, [
		"Content-Type: application/json",
		"Authorization: Bearer " + RAYA_PIN
	], HTTPClient.METHOD_POST, payload)
