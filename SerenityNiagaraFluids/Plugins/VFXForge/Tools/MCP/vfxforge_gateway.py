#!/usr/bin/env python3
"""Persistent MCP gateway that discovers Forge inside a running Unreal Editor.

The gateway itself is stable enough to register globally in Codex / Antigravity.
Unreal may be closed when this process starts; an editor connection is discovered
lazily when a tool is called.

OPSEC Guardrail:
Unlisted projects (such as client repositories lacking Config/ForgeSandbox.marker,
.vfxforge-allow, or an entry in VFXFORGE_ALLOWED_PROJECT_DIRS) are NEVER
auto-selected by discover() or active().
"""

from __future__ import annotations

import json
import ntpath
import os
import socket
import sys
import threading
import urllib.error
import urllib.request
from dataclasses import dataclass
from typing import Any
from urllib.parse import urlparse


if hasattr(sys.stdin, "reconfigure"):
    sys.stdin.reconfigure(encoding="utf-8", errors="strict")
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="strict")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="backslashreplace")


PROTOCOL_VERSION = "2025-03-26"
DEFAULT_PORTS = range(19090, 19101)
DEFAULT_PING_TIMEOUT_SEC = 8.0
MAX_RESPONSE_BYTES = 32 * 1024 * 1024
ALLOWLIST_MARKERS = (
    ("Config", "ForgeSandbox.marker"),
    (".vfxforge-allow",),
)


class GatewayError(RuntimeError):
    pass


def _normalize_abs_windows_or_os_path(raw_path: str) -> str:
    cleaned = str(raw_path or "").strip().strip('"')
    if not cleaned:
        return ""
    if not (ntpath.isabs(cleaned) or os.path.isabs(cleaned)):
        return ""
    return ntpath.normcase(ntpath.normpath(cleaned)).rstrip("\\/")


def _is_project_allowed(project_dir: str) -> bool:
    """Return True iff project_dir is authorized by sandbox marker or VFXFORGE_ALLOWED_PROJECT_DIRS."""
    raw = str(project_dir or "").strip().strip('"')
    norm_project = _normalize_abs_windows_or_os_path(raw)
    if not norm_project:
        return False

    disk_root = os.path.normpath(raw)
    for rel_parts in ALLOWLIST_MARKERS:
        marker_path = os.path.join(disk_root, *rel_parts)
        if os.path.isfile(marker_path):
            return True

    env_raw = os.environ.get("VFXFORGE_ALLOWED_PROJECT_DIRS", "")
    if env_raw:
        separators = ";" if ";" in env_raw else os.pathsep
        for entry in env_raw.split(separators):
            norm_allowed = _normalize_abs_windows_or_os_path(entry)
            if not norm_allowed:
                continue
            if norm_project == norm_allowed or norm_project.startswith(norm_allowed + "\\"):
                return True

    return False


def _is_timeout_exception(exc: BaseException | None) -> bool:
    visited: set[int] = set()
    stack: list[BaseException | None] = [exc]
    while stack:
        cur = stack.pop()
        if cur is None or id(cur) in visited:
            continue
        visited.add(id(cur))
        if isinstance(cur, (TimeoutError, socket.timeout)):
            return True
        if isinstance(cur, urllib.error.URLError) and isinstance(cur.reason, BaseException):
            stack.append(cur.reason)
        if "timed out" in str(cur).lower():
            return True
        stack.append(cur.__cause__)
        stack.append(cur.__context__)
    return False


def _get_ping_timeout_sec() -> float:
    raw = os.environ.get("VFXFORGE_PING_TIMEOUT_SEC", "").strip()
    if not raw:
        return DEFAULT_PING_TIMEOUT_SEC
    try:
        parsed = float(raw)
        return parsed if parsed > 0.0 else DEFAULT_PING_TIMEOUT_SEC
    except ValueError:
        return DEFAULT_PING_TIMEOUT_SEC


@dataclass
class UnrealSession:
    endpoint: str
    session_id: str
    info: dict[str, Any]

    @property
    def key(self) -> str:
        project = str(self.info.get("project_name") or "Unreal")
        pid = str(self.info.get("process_id") or "unknown")
        return f"{project}:{pid}:{self.endpoint}"


class VFXForgeHttpClient:
    def __init__(self, endpoint: str, timeout: float = 1800.0) -> None:
        self.endpoint = endpoint
        self.timeout = timeout
        self.session_id = ""
        self.server_instance_id = ""
        self._request_id = 0
        self._lock = threading.RLock()

    def probe_health(self, timeout: float) -> dict[str, Any] | None:
        """Probe off-GameThread forge/health RPC (or GET /mcp/health). Returns None if unsupported by an older binary."""
        with self._lock:
            self._request_id += 1
            payload = {
                "jsonrpc": "2.0",
                "id": self._request_id,
                "method": "forge/health",
            }
            previous_timeout = self.timeout
            self.timeout = timeout
            try:
                response, _ = self._post(payload)
            finally:
                self.timeout = previous_timeout

            if "error" in response:
                code = response["error"].get("code")
                if code == -32601:
                    return None
                raise GatewayError(str(response["error"].get("message", "Forge health probe failed.")))

            result = response.get("result")
            if not isinstance(result, dict) or not (result.get("ok") or result.get("success")):
                return None

            observed_instance = str(result.get("server_instance_id") or "")
            if observed_instance and self.server_instance_id and observed_instance != self.server_instance_id:
                # Upstream editor restarted on the same port; invalidate cached session_id before next meta-tool call.
                self.session_id = ""
            if observed_instance:
                self.server_instance_id = observed_instance
            return result

    def _post(self, payload: dict[str, Any], session_id: str = "") -> tuple[dict[str, Any], Any]:
        body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        headers = {"Content-Type": "application/json", "Accept": "application/json"}
        if session_id:
            headers["Mcp-Session-Id"] = session_id
        request = urllib.request.Request(self.endpoint, data=body, headers=headers, method="POST")
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                raw = response.read(MAX_RESPONSE_BYTES + 1)
                if len(raw) > MAX_RESPONSE_BYTES:
                    raise GatewayError("Forge response exceeded the gateway size limit.")
                parsed = json.loads(raw.decode("utf-8")) if raw else {}
                return parsed, response.headers
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            raise GatewayError(f"Cannot reach Forge at {self.endpoint}: {exc}") from exc
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise GatewayError(f"Forge returned invalid JSON at {self.endpoint}.") from exc

    def initialize(self) -> None:
        with self._lock:
            self._request_id += 1
            payload = {
                "jsonrpc": "2.0",
                "id": self._request_id,
                "method": "initialize",
                "params": {
                    "protocolVersion": PROTOCOL_VERSION,
                    "capabilities": {},
                    "clientInfo": {"name": "VFX Forge Gateway", "version": "0.2.0"},
                },
            }
            response, headers = self._post(payload)
            if "error" in response:
                raise GatewayError(str(response["error"].get("message", "Forge initialize failed.")))
            session_id = headers.get("Mcp-Session-Id", "")
            if not session_id:
                raise GatewayError("Forge did not return Mcp-Session-Id.")
            self.session_id = session_id
            notification = {"jsonrpc": "2.0", "method": "notifications/initialized", "params": {}}
            acknowledged, _ = self._post(notification, self.session_id)
            if "error" in acknowledged:
                self.session_id = ""
                raise GatewayError("Forge rejected notifications/initialized.")

    def call_meta_tool(self, name: str, arguments: dict[str, Any], *, allow_reconnect: bool = True) -> dict[str, Any]:
        with self._lock:
            if not self.session_id:
                self.initialize()
            self._request_id += 1
            payload = {
                "jsonrpc": "2.0",
                "id": self._request_id,
                "method": "tools/call",
                "params": {"name": name, "arguments": arguments},
            }
            response, _ = self._post(payload, self.session_id)
            if "error" in response and response["error"].get("data", {}).get("code") == "INVALID_SESSION":
                self.session_id = ""
                if not allow_reconnect:
                    raise GatewayError("Upstream session changed before dispatch. Recheck the selected editor; the tool was not retried.")
                self.initialize()
                self._request_id += 1
                payload["id"] = self._request_id
                response, _ = self._post(payload, self.session_id)
            if "error" in response:
                raise GatewayError(str(response["error"].get("message", "Forge tool call failed.")))
            result = response.get("result")
            if not isinstance(result, dict):
                raise GatewayError("Forge returned a malformed tool result.")
            return result


class VFXForgeGateway:
    _is_project_allowed = staticmethod(_is_project_allowed)

    def __init__(self) -> None:
        self.clients: dict[str, VFXForgeHttpClient] = {}
        self.active_endpoint = ""
        self.active_identity: tuple[str, str, str] | None = None
        self.active_project_dir = ""
        self.active_allow_unlisted = False
        self._last_busy_errors: list[GatewayError] = []

    @staticmethod
    def _raw_project_dir(session: UnrealSession) -> str:
        return str(session.info.get("project_dir") or "").strip()

    @staticmethod
    def _project_dir(session: UnrealSession) -> str:
        path = str(session.info.get("project_dir") or "")
        # A project name or relative path is not sufficient authority to retarget.
        return _normalize_abs_windows_or_os_path(path)

    @classmethod
    def _is_session_allowed(cls, session: UnrealSession) -> bool:
        return _is_project_allowed(cls._raw_project_dir(session))

    @staticmethod
    def _allowlist_error_message(sessions: list[UnrealSession]) -> str:
        described = ", ".join(
            f"{s.key} (project_dir={str(s.info.get('project_dir') or '<missing>')})"
            for s in sessions
        )
        return (
            f"PROJECT_NOT_IN_ALLOWLIST: Refusing to auto-target unlisted Unreal project(s): {described}. "
            "To authorize a sandbox project, create 'Config/ForgeSandbox.marker' (or '.vfxforge-allow') "
            "in the project root, add its path to VFXFORGE_ALLOWED_PROJECT_DIRS, or call "
            "select_session(session_id=..., allow_unlisted_project=True) explicitly."
        )

    @staticmethod
    def _identity(session: UnrealSession) -> tuple[str, str, str]:
        return (
            str(session.info.get("project_dir") or session.info.get("project_name") or "").replace("\\", "/").rstrip("/").casefold(),
            str(session.info.get("process_id") or ""),
            str(session.info.get("server_instance_id") or ""),
        )

    def _select(self, session: UnrealSession, *, allow_unlisted: bool = False) -> None:
        self.active_endpoint = session.endpoint
        self.active_identity = self._identity(session)
        self.active_project_dir = self._project_dir(session)
        self.active_allow_unlisted = allow_unlisted

    def _clear_selection(self) -> None:
        self.active_endpoint = ""
        self.active_identity = None
        self.active_project_dir = ""
        self.active_allow_unlisted = False

    @staticmethod
    def candidate_endpoints() -> list[str]:
        configured = [value.strip() for value in os.environ.get("VFXFORGE_ENDPOINTS", "").split(",") if value.strip()]
        defaults = [f"http://127.0.0.1:{port}/mcp" for port in DEFAULT_PORTS]
        return list(dict.fromkeys(configured + defaults))

    def _client(self, endpoint: str) -> VFXForgeHttpClient:
        if endpoint not in self.clients:
            timeout = float(os.environ.get("VFXFORGE_TOOL_TIMEOUT", "1800"))
            self.clients[endpoint] = VFXForgeHttpClient(endpoint, timeout=timeout)
        return self.clients[endpoint]

    @staticmethod
    def _is_reachable(endpoint: str) -> bool:
        parsed = urlparse(endpoint)
        if parsed.hostname not in {"127.0.0.1", "localhost", "::1"} or not parsed.port:
            return False
        try:
            with socket.create_connection((parsed.hostname, parsed.port), timeout=0.08):
                return True
        except OSError:
            return False

    def _inspect(self, endpoint: str) -> UnrealSession:
        client = self._client(endpoint)
        ping_timeout = _get_ping_timeout_sec()
        # Probe off-GameThread "forge/health" first so shader/Niagara compilation on GameThread
        # never blocks session discovery or triggers false unavailable timeouts; fall back to
        # GameThread System.ping only on older Forge binaries that return -32601.
        with client._lock:
            try:
                health = client.probe_health(timeout=ping_timeout)
            except GatewayError as exc:
                if _is_timeout_exception(exc) and self._is_reachable(endpoint):
                    raise GatewayError(
                        "EDITOR_BUSY_GAME_THREAD: Unreal Editor port is open but HTTP listener timed out; "
                        "do not retry duplicate mutations blindly."
                    ) from exc
                raise

            if isinstance(health, dict):
                return UnrealSession(endpoint=endpoint, session_id=client.session_id, info=health)

            previous_timeout = client.timeout
            client.timeout = ping_timeout
            try:
                result = client.call_meta_tool(
                    "call_tool",
                    {"toolset_name": "System", "tool_name": "ping", "arguments": {}},
                )
            except GatewayError as exc:
                if _is_timeout_exception(exc) and self._is_reachable(endpoint):
                    raise GatewayError(
                        "EDITOR_BUSY_GAME_THREAD: Unreal Editor port is open but GameThread is busy "
                        "(e.g. compiling shaders/Niagara); do not retry duplicate mutations blindly."
                    ) from exc
                raise
            finally:
                client.timeout = previous_timeout
        structured = result.get("structuredContent")
        if not isinstance(structured, dict) or not structured.get("success"):
            raise GatewayError(f"Endpoint {endpoint} did not identify as Forge.")
        observed_instance = str(structured.get("server_instance_id") or "")
        if observed_instance:
            client.server_instance_id = observed_instance
        return UnrealSession(endpoint=endpoint, session_id=client.session_id, info=structured)

    def discover(self) -> list[UnrealSession]:
        sessions: list[UnrealSession] = []
        busy_errors: list[GatewayError] = []
        for endpoint in self.candidate_endpoints():
            if not self._is_reachable(endpoint):
                continue
            try:
                sessions.append(self._inspect(endpoint))
            except GatewayError as exc:
                if str(exc).startswith("EDITOR_BUSY_GAME_THREAD:"):
                    busy_errors.append(exc)
                continue
        self._last_busy_errors = busy_errors
        if len(sessions) == 1 and not self.active_endpoint and self._is_session_allowed(sessions[0]):
            self._select(sessions[0], allow_unlisted=False)
        return sessions

    def active(self) -> UnrealSession:
        if self.active_endpoint:
            try:
                current = self._inspect(self.active_endpoint)
            except GatewayError as exc:
                if str(exc).startswith("EDITOR_BUSY_GAME_THREAD:"):
                    raise
                current = None
            if current is not None and self._identity(current) == self.active_identity:
                if not self._is_session_allowed(current) and not self.active_allow_unlisted:
                    self._clear_selection()
                    raise GatewayError(self._allowlist_error_message([current]))
                return current
            # Pre-dispatch recovery only. Never replay a request already sent to Unreal,
            # and never auto-recover onto an unlisted project without explicit re-selection.
            sessions = self.discover()
            if not sessions and self._last_busy_errors:
                raise self._last_busy_errors[0]
            if (
                len(sessions) == 1
                and self.active_project_dir
                and self._project_dir(sessions[0]) == self.active_project_dir
                and self._is_session_allowed(sessions[0])
            ):
                self._select(sessions[0], allow_unlisted=False)
                return sessions[0]
            raise GatewayError(
                "Selected editor unavailable or identity changed. Call select_session explicitly; "
                "no automatic retargeting to a different, unlisted, or ambiguous project."
            )

        sessions = self.discover()
        if not sessions:
            if self._last_busy_errors:
                raise self._last_busy_errors[0]
            raise GatewayError(
                "No Unreal Editor with Forge is connected. Open the project and use Tools > Forge: Connect."
            )
        allowed_sessions = [item for item in sessions if self._is_session_allowed(item)]
        if not allowed_sessions:
            raise GatewayError(self._allowlist_error_message(sessions))
        if len(sessions) > 1:
            choices = ", ".join(item.key for item in sessions)
            raise GatewayError(f"Multiple Unreal Editors are connected. Call select_session first: {choices}")
        self._select(allowed_sessions[0], allow_unlisted=False)
        return allowed_sessions[0]

    def select(self, session_key: str, *, allow_unlisted_project: bool = False) -> UnrealSession:
        sessions = self.discover()
        for session in sessions:
            if session.key == session_key or session.endpoint == session_key:
                allowed = self._is_session_allowed(session)
                if not allowed and not allow_unlisted_project:
                    raise GatewayError(self._allowlist_error_message([session]))
                self._select(session, allow_unlisted=(not allowed and allow_unlisted_project))
                return session
        if not sessions and self._last_busy_errors:
            raise self._last_busy_errors[0]
        raise GatewayError(f"Forge session not found: {session_key}")

    @staticmethod
    def _tool_result(payload: dict[str, Any], is_error: bool = False) -> dict[str, Any]:
        return {
            "content": [{"type": "text", "text": json.dumps(payload, ensure_ascii=False)}],
            "structuredContent": payload,
            "isError": is_error,
        }

    @staticmethod
    def tool_definitions() -> list[dict[str, Any]]:
        empty = {"type": "object", "properties": {}, "additionalProperties": False}
        return [
            {"name": "list_sessions", "description": "Lists running Unreal Editors that expose Forge.", "inputSchema": empty},
            {
                "name": "select_session",
                "description": "Selects the Unreal Editor that subsequent Forge calls target.",
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "session_id": {"type": "string"},
                        "allow_unlisted_project": {
                            "type": "boolean",
                            "default": False,
                            "description": (
                                "Set true only when explicitly authorized to target a project outside "
                                "VFXFORGE_ALLOWED_PROJECT_DIRS that lacks Config/ForgeSandbox.marker."
                            ),
                        },
                    },
                    "required": ["session_id"],
                    "additionalProperties": False,
                },
            },
            {"name": "get_active_session", "description": "Returns the currently selected Unreal Editor.", "inputSchema": empty},
            {"name": "list_toolsets", "description": "Lists Forge toolsets in the active Unreal Editor.", "inputSchema": empty},
            {
                "name": "describe_toolset",
                "description": "Describes one Forge toolset in the active Unreal Editor (supports optional keyword filter).",
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "toolset_name": {"type": "string"},
                        "filter": {
                            "type": "string",
                            "description": "Optional whitespace-separated keyword filter matched case-insensitively against tool name and description.",
                        },
                    },
                    "required": ["toolset_name"],
                    "additionalProperties": False,
                },
            },
            {
                "name": "call_tool",
                "description": "Calls one Forge tool in the active Unreal Editor.",
                "inputSchema": {
                    "type": "object",
                    "properties": {
                        "toolset_name": {"type": "string"},
                        "tool_name": {"type": "string"},
                        "arguments": {"type": "object"},
                    },
                    "required": ["toolset_name", "tool_name", "arguments"],
                    "additionalProperties": False,
                },
            },
            {"name": "get_full_manifest", "description": "Returns all Forge tool schemas from the active Unreal Editor.", "inputSchema": empty},
        ]

    def call_tool(self, name: str, arguments: dict[str, Any]) -> dict[str, Any]:
        if name == "list_sessions":
            sessions = self.discover()
            return self._tool_result(
                {
                    "success": True,
                    "active_endpoint": self.active_endpoint,
                    "sessions": [
                        {
                            "session_id": item.key,
                            "endpoint": item.endpoint,
                            **item.info,
                            "allowed_by_policy": self._is_session_allowed(item),
                        }
                        for item in sessions
                    ],
                }
            )
        if name == "select_session":
            session_id = arguments.get("session_id")
            if not isinstance(session_id, str) or not session_id:
                raise GatewayError("select_session requires a non-empty session_id.")
            allow_unlisted = arguments.get("allow_unlisted_project", False)
            if not isinstance(allow_unlisted, bool):
                raise GatewayError("select_session allow_unlisted_project must be a boolean.")
            session = self.select(session_id, allow_unlisted_project=allow_unlisted)
            return self._tool_result(
                {
                    "success": True,
                    "session_id": session.key,
                    "endpoint": session.endpoint,
                    **session.info,
                    "allowed_by_policy": self._is_session_allowed(session),
                    "allow_unlisted_override": self.active_allow_unlisted,
                }
            )
        if name == "get_active_session":
            session = self.active()
            return self._tool_result(
                {
                    "success": True,
                    "session_id": session.key,
                    "endpoint": session.endpoint,
                    **session.info,
                    "allowed_by_policy": self._is_session_allowed(session),
                    "allow_unlisted_override": self.active_allow_unlisted,
                }
            )

        session = self.active()
        # A restart between identity check and dispatch must not replay a mutation
        # on a new process. Only the read-only identity probe may reconnect.
        upstream = self._client(session.endpoint).call_meta_tool(name, arguments, allow_reconnect=False)
        return upstream


def jsonrpc_result(request_id: Any, result: dict[str, Any]) -> dict[str, Any]:
    return {"jsonrpc": "2.0", "id": request_id, "result": result}


def jsonrpc_error(request_id: Any, code: int, message: str) -> dict[str, Any]:
    return {"jsonrpc": "2.0", "id": request_id, "error": {"code": code, "message": message}}


def handle_request(gateway: VFXForgeGateway, request: dict[str, Any]) -> dict[str, Any] | None:
    request_id = request.get("id")
    method = request.get("method")
    if method == "initialize":
        return jsonrpc_result(
            request_id,
            {
                "protocolVersion": PROTOCOL_VERSION,
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "VFX Forge Gateway", "version": "0.2.0"},
                "instructions": (
                    "Use list_sessions and verify the selected project before mutation. "
                    "Unlisted projects are blocked by default unless Config/ForgeSandbox.marker exists "
                    "or select_session(..., allow_unlisted_project=True) is explicitly authorized. "
                    "Discover child tools with list_toolsets and describe_toolset. "
                    "Invoke them through call_tool with toolset_name, tool_name, and nested arguments; "
                    "child names are not root meta-tools. Follow the discovered input_schema "
                    "and satisfy Knowledge and MaterialAnalysis gates before mutation."
                ),
            },
        )
    if method == "notifications/initialized":
        return None
    if method == "ping":
        return jsonrpc_result(request_id, {})
    if method == "tools/list":
        return jsonrpc_result(request_id, {"tools": gateway.tool_definitions()})
    if method != "tools/call":
        return jsonrpc_error(request_id, -32601, f"Unsupported method: {method}")

    params = request.get("params")
    if not isinstance(params, dict) or not isinstance(params.get("name"), str):
        return jsonrpc_error(request_id, -32602, "tools/call requires string name and object arguments.")
    arguments = params.get("arguments", {})
    if not isinstance(arguments, dict):
        return jsonrpc_error(request_id, -32602, "tools/call arguments must be an object.")
    try:
        return jsonrpc_result(request_id, gateway.call_tool(params["name"], arguments))
    except GatewayError as exc:
        return jsonrpc_result(request_id, gateway._tool_result({"success": False, "error": str(exc)}, is_error=True))


def serve() -> None:
    gateway = VFXForgeGateway()
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            request = json.loads(line)
            if not isinstance(request, dict):
                raise ValueError("request must be an object")
            response = handle_request(gateway, request)
        except (json.JSONDecodeError, ValueError) as exc:
            response = jsonrpc_error(None, -32700, f"Invalid JSON-RPC request: {exc}")
        except Exception as exc:
            response = jsonrpc_error(request.get("id") if isinstance(request, dict) else None, -32603, f"Internal gateway error: {exc}")
        if response is not None:
            sys.stdout.write(json.dumps(response, separators=(",", ":"), ensure_ascii=False) + "\n")
            sys.stdout.flush()


if __name__ == "__main__":
    serve()
