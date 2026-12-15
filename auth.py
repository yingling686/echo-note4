#!/usr/bin/env python3
"""WithEcho OAuth 认证（公开应用：PKCE S256 + 本机回调，无 client_secret）。

命令：
  python auth.py login    # 打开浏览器完成授权，令牌存 ~/.withecho/credentials.json
  python auth.py login --device       # 设备码登录第一步：取验证页地址与设备码，立即返回
  python auth.py login --device-wait  # 设备码登录第二步：等用户在验证页同意后取令牌
  python auth.py refresh  # 手动刷新令牌（fetch.py 会自动调用，一般无需手动）
  python auth.py status   # 查看登录态
  python auth.py logout   # 吊销令牌并删除本地凭证

仅用 Python 3 标准库。错误以 JSON 输出到 stderr 并非 0 退出。
"""

import base64
import contextlib
import hashlib
import html
import http.client
import http.server
import json
import os
import secrets
import socket
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

API_BASE = os.environ.get("WITHECHO_API_BASE", "https://api.withecho.cn").rstrip("/")
CLIENT_ID = os.environ.get("WITHECHO_CLIENT_ID", "01KZ811QEVV9ZYBQM3NXYXQT8Z")
SCOPES = "profile daily:read diary:read muse:read craft:read asr:read skill_output:read todo:read"
BASE_DIR = os.path.expanduser("~/.withecho")  # 凭证/缓存根目录，整体 0700
CRED_PATH = os.path.join(BASE_DIR, "credentials.json")
CRED_LOCK_PATH = CRED_PATH + ".lock"
DEVICE_LOGIN_PATH = os.path.join(BASE_DIR, "device_login.json")  # 进行中的设备码登录
DEVICE_CODE_GRANT = "urn:ietf:params:oauth:grant-type:device_code"
DEVICE_WAIT_TIMEOUT = 90  # --device-wait 单次最多等这么久（要短于 agent 执行命令的超时）；没等到可以再跑一次
# 设备码轮询里不是结局的错误：继续等。限流与服务端临时故障（发版切换时的 5xx）都在此列
DEVICE_RETRYABLE = ("authorization_pending", "slow_down", "temporarily_unavailable", "server_error")
LOGIN_TIMEOUT = 300  # 等待浏览器回调的秒数
REFRESH_AHEAD = 300  # access_token 剩余不足 5 分钟即提前刷新

# urllib 只把「发请求」阶段的错包成 URLError；等响应、读响应体阶段的超时、连接重置、
# 对端断开、响应截断都是裸异常。这类错误下服务端可能已经处理了请求，一律按网络错误对待
NETWORK_ERRORS = (OSError, http.client.HTTPException, ValueError)


def network_reason(e: Exception) -> str:
    return str(getattr(e, "reason", None) or e) or type(e).__name__


def b64url(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode()


def check_api_base():
    """令牌走 Bearer 头，非本机地址必须 https，防止环境变量误配成 http 明文传令牌。"""
    u = urllib.parse.urlsplit(API_BASE)
    if u.scheme == "https":
        return
    if u.scheme == "http" and u.hostname in ("127.0.0.1", "localhost", "::1"):
        return  # 本机联调放行
    raise die("insecure_api_base",
              "WITHECHO_API_BASE 必须为 https（本机 127.0.0.1/localhost 除外）：%s" % API_BASE)


def private_makedirs(path: str):
    """建目录并把 BASE_DIR 到 path 的每一级都收紧为 0700（已存在也收一次）。
    凭证、响应缓存、ASR 原文都放在 BASE_DIR 下，不能依赖 umask；
    os.makedirs 的 mode 只对最末一级生效，中间层要逐级 chmod。"""
    os.makedirs(path, mode=0o700, exist_ok=True)
    base = os.path.realpath(BASE_DIR)
    cur = os.path.realpath(path)
    while True:
        try:
            os.chmod(cur, 0o700)
        except OSError:
            pass
        if cur == base or not cur.startswith(base + os.sep):
            break
        cur = os.path.dirname(cur)


def die(error: str, description: str = "") -> "SystemExit":
    print(json.dumps({"error": error, "error_description": description},
                     ensure_ascii=False), file=sys.stderr)
    return SystemExit(1)


# ---------- 凭证存取 ----------

def load_credentials():
    try:
        with open(CRED_PATH, encoding="utf-8") as f:
            return json.load(f)
    except (FileNotFoundError, json.JSONDecodeError):
        return None


def save_credentials(token: dict):
    """令牌落盘。refresh_token 轮换后旧值即废，必须原子写入（tmp + replace）。
    scope 以服务端本次响应为准——刷新时会按当下的授权关系与应用允许范围重定，可能比上次窄。"""
    creds = {
        "access_token": token["access_token"],
        "refresh_token": token["refresh_token"],
        "expires_at": int(time.time()) + int(token.get("expires_in", 7200)),
        "scope": token.get("scope", ""),
        "openid": token.get("openid", ""),
    }
    private_makedirs(os.path.dirname(CRED_PATH))
    tmp = CRED_PATH + ".tmp"
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)  # 创建即 0600，不留窗口
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(creds, f, ensure_ascii=False, indent=2)
    os.chmod(tmp, 0o600)
    os.replace(tmp, CRED_PATH)
    return creds


def delete_credentials():
    try:
        os.remove(CRED_PATH)
    except FileNotFoundError:
        pass


# ---------- 跨进程锁 ----------
# refresh 会轮换作废旧 refresh_token，并发刷新（同机多个 fetch.py 同时跑）
# 会拿同一个旧 rt 二次提交，触发服务端重用检测撤销全部令牌，必须串行。

try:
    import fcntl

    def _lock_file(f):
        fcntl.flock(f.fileno(), fcntl.LOCK_EX)
except ImportError:  # Windows
    import msvcrt

    def _lock_file(f):
        while True:  # msvcrt 内部只重试 10 秒，包一层等到拿到为止
            try:
                f.seek(0)
                msvcrt.locking(f.fileno(), msvcrt.LK_LOCK, 1)
                return
            except OSError:
                time.sleep(0.5)


def creds_not_writable(e: OSError) -> "SystemExit":
    return die("creds_dir_not_writable",
               "凭证目录 %s 不可写（%s），已取消刷新以免丢失新令牌；请在可写该目录的环境下重试"
               % (BASE_DIR, e))


@contextlib.contextmanager
def cred_lock():
    """锁随文件句柄关闭/进程退出自动释放，不会留死锁。"""
    try:
        private_makedirs(os.path.dirname(CRED_PATH))
        f = open(CRED_LOCK_PATH, "a")
    except OSError as e:
        raise creds_not_writable(e)
    with f:
        _lock_file(f)
        yield


def assert_creds_writable():
    """刷新会轮换 refresh_token：新值存不下来、旧值又已作废，下次刷新就会被服务端判为重放、
    撤销全部令牌。所以发请求前先确认凭证目录能新建文件，写不了就不刷。持锁调用。"""
    probe = CRED_PATH + ".probe"
    try:
        os.close(os.open(probe, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600))
        os.remove(probe)
    except OSError as e:
        raise creds_not_writable(e)


# ---------- OAuth 请求 ----------

def token_endpoint(data: dict, path: str = "/oauth/token") -> dict:
    """POST /oauth/token（或 path 指定的同契约端点）。成功返回 JSON；HTTP 4xx/5xx 返回 {"error": ...}；
    网络错误抛 NETWORK_ERRORS 之一。"""
    check_api_base()
    body = urllib.parse.urlencode(data).encode()
    req = urllib.request.Request(
        API_BASE + path, data=body,
        headers={"Content-Type": "application/x-www-form-urlencoded"})
    try:
        with urllib.request.urlopen(req, timeout=30) as resp:
            return json.load(resp)
    except urllib.error.HTTPError as e:
        try:
            return json.load(e)
        except json.JSONDecodeError:
            return {"error": "http_%d" % e.code}


def token_request(data: dict) -> dict:
    try:
        result = token_endpoint(data)
    except NETWORK_ERRORS as e:
        raise die("network_error", network_reason(e))
    if "error" in result:
        raise die(result["error"], result.get("error_description", ""))
    return result


def refresh(known: dict = None) -> dict:
    """刷新令牌（跨进程串行）。

    known 传调用方手里已失效的凭证：拿到锁后若磁盘上的 refresh_token 已与之
    不同，说明并发的另一个进程刚刷新过，直接复用其结果，不再发请求。
    invalid_grant（过期/已撤销）时清除本地凭证，引导重新 login。
    """
    with cred_lock():
        creds = load_credentials()
        if not creds:
            raise die("not_logged_in", "请先运行: python auth.py login")
        if known and creds["refresh_token"] != known["refresh_token"]:
            return creds
        assert_creds_writable()

        result = None
        for attempt in (1, 2, 3):
            try:
                result = token_endpoint({
                    "grant_type": "refresh_token",
                    "refresh_token": creds["refresh_token"],
                    "client_id": CLIENT_ID,
                })
            except NETWORK_ERRORS as e:
                result = {"error": "network_error", "error_description": network_reason(e)}
            err = result.get("error", "")
            # 网络错误/5xx 重试：请求可能已被服务端处理而响应丢失，
            # 旧 refresh_token 在服务端宽限窗内重放仍可拿到新令牌
            if attempt < 3 and (err == "network_error" or err == "server_error"
                                or err.startswith("http_5")):
                time.sleep(attempt * 2)
                continue
            break

        if result.get("error") == "invalid_grant":
            delete_credentials()
            raise die("invalid_grant", "授权已过期或被撤销（服务端：%s），请重新运行: python auth.py login"
                      % (result.get("error_description") or "-"))
        if "error" in result:
            raise die(result["error"], result.get("error_description", ""))
        try:
            return save_credentials(result)
        except OSError as e:
            raise die("creds_write_failed",
                      "新令牌写盘失败（%s），本地留的是已作废的旧令牌；"
                      "请尽快在可写 %s 的环境下重试，间隔过久需重新 login" % (e, BASE_DIR))


def ensure_fresh() -> dict:
    """fetch.py 的入口：返回可用凭证，快过期时自动刷新。"""
    creds = load_credentials()
    if not creds:
        raise die("not_logged_in", "请先运行: python auth.py login")
    if creds["expires_at"] - time.time() < REFRESH_AHEAD:
        return refresh(known=creds)
    return creds


# ---------- login ----------

CALLBACK_HTML = """<!doctype html><meta charset="utf-8">
<title>WithEcho 授权完成</title>
<body style="font-family:system-ui;text-align:center;padding-top:15vh">
<h2>{msg}</h2><p>可以关闭此页面，回到终端继续。</p></body>"""


def device_name():
    """本机主机名：显示在 WithEcho App「授权管理」的设备列表里，供用户分辨是哪台机器。"""
    try:
        return socket.gethostname()[:64]
    except OSError:
        return ""


def login():
    check_api_base()
    verifier = b64url(secrets.token_bytes(32))
    challenge = b64url(hashlib.sha256(verifier.encode()).digest())
    state = b64url(secrets.token_bytes(16))
    result = {}

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            parsed = urllib.parse.urlparse(self.path)
            if parsed.path != "/callback":
                self.send_error(404)
                return
            q = urllib.parse.parse_qs(parsed.query)
            code = q.get("code", [""])[0]
            error = q.get("error", [""])[0]
            if not code and not error:
                # 既无 code 也无 error 的请求（浏览器里任意页面都能向 localhost 打探）
                # 不算回调结果，不结束等待，避免被打断登录
                self.send_error(400)
                return
            result["code"], result["error"] = code, error
            result["error_description"] = q.get("error_description", [""])[0]
            result["state"] = q.get("state", [""])[0]
            ok = code and not error
            # error 来自 URL 查询串，进 HTML 前必须转义
            msg = "授权成功" if ok else "授权未完成（%s）" % html.escape(error)
            body = CALLBACK_HTML.format(msg=msg).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):  # 静默默认访问日志
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    port = server.server_address[1]
    redirect_uri = "http://127.0.0.1:%d/callback" % port

    auth_url = API_BASE + "/oauth/authorize?" + urllib.parse.urlencode({
        "response_type": "code",
        "client_id": CLIENT_ID,
        "redirect_uri": redirect_uri,
        "scope": SCOPES,
        "state": state,
        "code_challenge": challenge,
        "code_challenge_method": "S256",
        "device_name": device_name(),
    })

    print("已打开浏览器，请完成 WithEcho 授权。若未自动打开，请手动访问：\n\n  %s\n" % auth_url,
          file=sys.stderr)
    webbrowser.open(auth_url)

    server.timeout = 1
    deadline = time.time() + LOGIN_TIMEOUT
    try:
        while not result and time.time() < deadline:
            server.handle_request()
    finally:
        server.server_close()

    if not result:
        raise die("timeout", "等待授权回调超时（%d 秒），请重试" % LOGIN_TIMEOUT)
    if result["state"] != state:
        raise die("state_mismatch", "state 校验失败，请重试")
    if result["error"] == "invalid_scope":
        # 申请的 scope 超出了本应用在 WithEcho 侧当前允许的范围（权限被收回），
        # 重试无意义，如实告知用户
        raise die("invalid_scope", "WithEcho 当前未向本应用开放全部所需权限，无法完成授权："
                  + (result["error_description"] or SCOPES))
    if result["error"]:
        raise die(result["error"], result["error_description"] or "用户拒绝或授权失败")

    token = token_request({
        "grant_type": "authorization_code",
        "code": result["code"],
        "redirect_uri": redirect_uri,
        "client_id": CLIENT_ID,
        "code_verifier": verifier,
    })
    finish_login(token)


def finish_login(token: dict):
    creds = save_credentials(token)
    granted = creds["scope"].split()
    print(json.dumps({"logged_in": True, "openid": creds["openid"],
                      "scope": creds["scope"],
                      # 用户在授权页可逐项勾选，这里列出本次没给的（对应命令会报 insufficient_scope）
                      "missing_scope": [s for s in SCOPES.split() if s not in granted]},
                     ensure_ascii=False))


# ---------- 设备码登录 ----------
# 本机回调要求浏览器和本脚本在同一台机器上。脚本跑在云端 / 远程 agent 里时，用户的浏览器
# 跳不回这里的 127.0.0.1，改用设备码：用户在任意浏览器打开验证页输入设备码，脚本轮询取令牌。
# 分两条命令，是因为 agent 要等命令结束才看得到输出——第一条必须立刻返回，好把地址交给用户。

def device_start():
    try:
        result = token_endpoint({"client_id": CLIENT_ID, "scope": SCOPES,
                                 "device_name": device_name()}, "/oauth/device_authorization")
    except NETWORK_ERRORS as e:
        raise die("network_error", network_reason(e))
    if "error" in result:
        raise die(result["error"], result.get("error_description", ""))
    if not all(result.get(k) for k in ("device_code", "user_code", "verification_uri")):
        # 被网关 / 全站限流拦下时回的是站内信封（{"code":429,"message":...}），不是 OAuth 的错误体
        raise die("device_start_failed",
                  str(result.get("message") or "服务端没有返回设备码，请稍后重试"))

    private_makedirs(BASE_DIR)
    fd = os.open(DEVICE_LOGIN_PATH, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump({"device_code": result["device_code"],
                   "interval": int(result.get("interval", 5)),
                   "expires_at": int(time.time()) + int(result.get("expires_in", 600))}, f)
    print(json.dumps({
        "verification_uri": result["verification_uri"],
        "verification_uri_complete": result.get("verification_uri_complete", ""),
        "user_code": result["user_code"],
        "expires_in": int(result.get("expires_in", 600)),
        "next": "把地址和设备码交给用户；用户在页面上同意后运行 python auth.py login --device-wait",
    }, ensure_ascii=False))


def clear_device_login():
    try:
        os.remove(DEVICE_LOGIN_PATH)
    except FileNotFoundError:
        pass


def device_wait():
    try:
        with open(DEVICE_LOGIN_PATH, encoding="utf-8") as f:
            pending = json.load(f)
    except (FileNotFoundError, json.JSONDecodeError):
        raise die("no_device_login", "没有进行中的设备码登录，请先运行: python auth.py login --device")

    interval = max(1, int(pending.get("interval", 5)))
    deadline = min(pending["expires_at"], time.time() + DEVICE_WAIT_TIMEOUT)
    while True:
        try:
            result = token_endpoint({"grant_type": DEVICE_CODE_GRANT,
                                     "device_code": pending["device_code"], "client_id": CLIENT_ID})
        except NETWORK_ERRORS:
            result = {"error": "authorization_pending"}  # 网络抖动：下一轮再问
        error = result.get("error")
        if not error and not result.get("access_token"):
            error = "server_error"  # 既没有令牌也没有 error：不是令牌端点自己的响应，下一轮再问
        if not error:
            clear_device_login()
            finish_login(result)
            return
        if error == "slow_down":
            interval += 5
        elif error not in DEVICE_RETRYABLE and not error.startswith("http_5"):
            clear_device_login()
            if error == "expired_token":
                raise die(error, "设备码已过期或已失效，请重新运行: python auth.py login --device")
            if error == "access_denied":
                raise die(error, "用户在验证页拒绝了授权，或一项权限都没勾")
            raise die(error, result.get("error_description", ""))
        if time.time() + interval > deadline:
            break
        time.sleep(interval)

    if time.time() + interval > pending["expires_at"]:
        clear_device_login()
        raise die("expired_token", "设备码已过期，请重新运行: python auth.py login --device")
    raise die("authorization_pending",
              "用户还没在验证页完成授权；完成后再运行一次: python auth.py login --device-wait")


# ---------- status / logout ----------

def status():
    creds = load_credentials()
    if not creds:
        print(json.dumps({"logged_in": False}))
        return
    granted = creds.get("scope", "").split()
    print(json.dumps({
        "logged_in": True,
        "openid": creds.get("openid", ""),
        "scope": creds.get("scope", ""),
        # 令牌 scope 会随授权关系 / 应用允许范围在刷新时自动收窄，
        # 这里列出相对 skill 所需缺了哪些，缺的对应命令会报 insufficient_scope
        "missing_scope": [s for s in SCOPES.split() if s not in granted],
        "access_token_expires_in": max(0, int(creds["expires_at"] - time.time())),
    }, ensure_ascii=False))


def logout():
    creds = load_credentials()
    if creds:
        check_api_base()
        # RFC 7009 不级联：refresh / access 各吊销一次，恒 200
        for token in (creds.get("refresh_token"), creds.get("access_token")):
            if not token:
                continue
            body = urllib.parse.urlencode({"token": token, "client_id": CLIENT_ID}).encode()
            req = urllib.request.Request(
                API_BASE + "/oauth/revoke", data=body,
                headers={"Content-Type": "application/x-www-form-urlencoded"})
            try:
                urllib.request.urlopen(req, timeout=30).read()
            except (urllib.error.URLError, OSError):
                pass  # 吊销尽力而为，本地凭证一定删
    delete_credentials()
    print(json.dumps({"logged_in": False}))


def refresh_cmd():
    refresh()
    print(json.dumps({"refreshed": True}))


def main():
    commands = {"login": login, "refresh": refresh_cmd, "status": status, "logout": logout}
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd not in commands:
        print("用法: python auth.py {login [--device|--device-wait]|refresh|status|logout}", file=sys.stderr)
        sys.exit(2)
    if cmd == "login" and "--device" in sys.argv[2:]:
        device_start()
    elif cmd == "login" and "--device-wait" in sys.argv[2:]:
        device_wait()
    else:
        commands[cmd]()


if __name__ == "__main__":
    main()
