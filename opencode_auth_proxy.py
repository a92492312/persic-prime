#!/usr/bin/env python3
"""Мини-прокси перед OpenCode: принимает логин youkai92 / qaz1wsx2
и передаёт запросы в локальный OpenCode с его штатным логином opencode."""
import base64
import asyncio

from aiohttp import web, ClientSession, WSMsgType

LISTEN_HOST = "127.0.0.1"
LISTEN_PORT = 4097
BACKEND = "http://127.0.0.1:4096"
BACKEND_WS = "ws://127.0.0.1:4096"

ALLOWED_USER = "youkai92"
ALLOWED_PASS = "qaz1wsx2"
BACKEND_AUTH = "Basic " + base64.b64encode(b"opencode:qaz1wsx2").decode()

HOP_HEADERS = {
    "connection", "keep-alive", "proxy-authenticate", "proxy-authorization",
    "te", "trailers", "transfer-encoding", "upgrade", "host", "authorization",
    "content-length",
}


def check_auth(request: web.Request) -> bool:
    hdr = request.headers.get("Authorization", "")
    if not hdr.startswith("Basic "):
        return False
    try:
        raw = base64.b64decode(hdr[6:]).decode("utf-8", "replace")
    except Exception:
        return False
    if ":" not in raw:
        return False
    user, pwd = raw.split(":", 1)
    return user == ALLOWED_USER and pwd == ALLOWED_PASS


@web.middleware
async def auth_middleware(request: web.Request, handler):
    if not check_auth(request):
        return web.Response(
            status=401,
            text="Требуется авторизация",
            headers={"WWW-Authenticate": 'Basic realm="OpenCode"'},
        )
    return await handler(request)


async def proxy_ws(request: web.Request) -> web.StreamResponse:
    headers = {k: v for k, v in request.headers.items() if k.lower() not in HOP_HEADERS}
    protocols = [p.strip() for p in request.headers.get("Sec-WebSocket-Protocol", "").split(",") if p.strip()]
    ws_server = web.WebSocketResponse(protocols=protocols)
    await ws_server.prepare(request)

    async with ClientSession() as session:
        url = BACKEND_WS + request.rel_url.path_qs
        try:
            async with session.ws_connect(url, headers=headers, protocols=protocols, autoping=True) as ws_client:
                async def client_to_server():
                    async for msg in ws_server:
                        if msg.type == WSMsgType.TEXT:
                            await ws_client.send_str(msg.data)
                        elif msg.type == WSMsgType.BINARY:
                            await ws_client.send_bytes(msg.data)
                        elif msg.type in (WSMsgType.CLOSE, WSMsgType.CLOSING, WSMsgType.CLOSED, WSMsgType.ERROR):
                            break

                async def server_to_client():
                    async for msg in ws_client:
                        if msg.type == WSMsgType.TEXT:
                            await ws_server.send_str(msg.data)
                        elif msg.type == WSMsgType.BINARY:
                            await ws_server.send_bytes(msg.data)
                        elif msg.type in (WSMsgType.CLOSE, WSMsgType.CLOSING, WSMsgType.CLOSED, WSMsgType.ERROR):
                            break

                task = asyncio.create_task(server_to_client())
                await client_to_server()
                task.cancel()
        except Exception:
            pass
    return ws_server


async def proxy_http(request: web.Request) -> web.StreamResponse:
    headers = {k: v for k, v in request.headers.items() if k.lower() not in HOP_HEADERS}
    headers["Authorization"] = BACKEND_AUTH
    body = await request.read()
    async with ClientSession(auto_decompress=False) as session:
        url = BACKEND + request.rel_url.path_qs
        async with session.request(request.method, url, headers=headers, data=body, allow_redirects=False) as resp:
            out_headers = {k: v for k, v in resp.headers.items() if k.lower() not in HOP_HEADERS}
            resp_out = web.StreamResponse(status=resp.status, headers=out_headers)
            await resp_out.prepare(request)
            async for chunk in resp.content.iter_any():
                await resp_out.write(chunk)
            await resp_out.write_eof()
            return resp_out


async def handle(request: web.Request) -> web.StreamResponse:
    if request.headers.get("Upgrade", "").lower() == "websocket":
        return await proxy_ws(request)
    return await proxy_http(request)


app = web.Application(middlewares=[auth_middleware], client_max_size=1024 ** 3)
app.router.add_route("*", "/{tail:.*}", handle)

if __name__ == "__main__":
    web.run_app(app, host=LISTEN_HOST, port=LISTEN_PORT, print=None, access_log=None)
