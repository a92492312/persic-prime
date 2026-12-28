import asyncio, time, os, base64
from contextlib import asynccontextmanager
from fastapi import FastAPI
from pydantic import BaseModel
from playwright.async_api import async_playwright
import uvicorn

PROFILE_DIR = os.path.expanduser("~/.cache/raya/ds_browser_profile")
TARGET_URL = base64.b64decode("aHR0cHM6Ly9jaGF0LmRlZXBzZWVrLmNvbS8=").decode()
page = None
lock = asyncio.Lock()

@asynccontextmanager
async def lifespan(app: FastAPI):
    global page
    pw = await async_playwright().start()
    ctx = await pw.chromium.launch_persistent_context(
        PROFILE_DIR,
        headless=False,
        user_agent="Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
        args=["--disable-blink-features=AutomationControlled", "--no-sandbox"]
    )
    page = ctx.pages[0] if ctx.pages else await ctx.new_page()
    await page.goto(TARGET_URL)
    yield
    await ctx.close()
    await pw.stop()

app = FastAPI(lifespan=lifespan)

class ChatReq(BaseModel):
    model: str = "deepseek-browser"
    messages: list

@app.post("/v1/chat/completions")
async def chat(req: ChatReq):
    async with lock:
        # Берём последнее сообщение пользователя (и системный контекст до 3500 символов)
        user_msgs = [m["content"] for m in req.messages if m.get("role") == "user"]
        sys_msgs = [m["content"] for m in req.messages if m.get("role") == "system"]
        last_user = user_msgs[-1] if user_msgs else ""
        sys_ctx = (sys_msgs[0][:2500] + "\n\n") if sys_msgs else ""
        prompt = (sys_ctx + last_user)[-6000:]

        prev_cnt = await page.locator(".ds-markdown").count()
        box = page.locator("textarea").first
        await box.fill(prompt)
        await page.keyboard.press("Enter")

        # Ждём появления нового блока ответа .ds-markdown
        for _ in range(30):
            if await page.locator(".ds-markdown").count() > prev_cnt:
                break
            await asyncio.sleep(0.5)

        prev, stable = "", 0
        for _ in range(90):
            blocks = page.locator(".ds-markdown")
            cnt = await blocks.count()
            cur = await blocks.nth(cnt - 1).inner_text() if cnt > prev_cnt else ""
            if cur and cur == prev:
                stable += 1
                if stable >= 2:
                    break
            else:
                stable = 0
                prev = cur
            await asyncio.sleep(0.8)

        return {
            "id": f"chatcmpl-{int(time.time())}",
            "object": "chat.completion",
            "choices": [{"index": 0, "message": {"role": "assistant", "content": prev or "Пустой ответ от DeepSeek"}, "finish_reason": "stop"}]
        }

if __name__ == "__main__":
    uvicorn.run(app, host="127.0.0.1", port=8088)
