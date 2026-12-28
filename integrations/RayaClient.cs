// Пример для Unity (C#). Использует встроенный UnityWebRequest.
using System.Text;
using UnityEngine;
using UnityEngine.Networking;

public static class RayaClient
{
    const string Url = "http://127.0.0.1:8765/v1/chat/completions";
    const string Pin = "3826";

    [System.Serializable] class Message { public string role; public string content; }
    [System.Serializable] class Request { public string model = "raya-prime"; public Message[] messages; }
    [System.Serializable] class Choice { public Message message; }
    [System.Serializable] class Response { public Choice[] choices; }

    public static IEnumerator AskRaya(string text, System.Action<string> onReply)
    {
        var body = JsonUtility.ToJson(new Request {
            messages = new[] { new Message { role = "user", content = text } }
        });
        using var req = new UnityWebRequest(Url, "POST");
        req.uploadHandler = new UploadHandlerRaw(Encoding.UTF8.GetBytes(body));
        req.downloadHandler = new DownloadHandlerBuffer();
        req.SetRequestHeader("Content-Type", "application/json");
        req.SetRequestHeader("Authorization", "Bearer " + Pin);
        yield return req.SendWebRequest();
        if (req.result != UnityWebRequest.Result.Success) { onReply?.Invoke("Ошибка Райи: " + req.error); yield break; }
        var parsed = JsonUtility.FromJson<Response>(req.downloadHandler.text);
        onReply?.Invoke(parsed.choices[0].message.content);
    }
}
