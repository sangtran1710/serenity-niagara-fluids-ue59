import os
import socket
import tempfile
import unittest
import urllib.error
from pathlib import Path
from unittest import mock

import vfxforge_gateway as gw
from vfxforge_gateway import (
    DEFAULT_PING_TIMEOUT_SEC,
    GatewayError,
    UnrealSession,
    VFXForgeGateway,
    _get_ping_timeout_sec,
    _is_project_allowed,
)


def _make_session(
    project_name: str,
    project_dir: str,
    *,
    port: int = 19090,
    pid: int = 4242,
    instance_id: str = "inst-1",
) -> UnrealSession:
    endpoint = f"http://127.0.0.1:{port}/mcp"
    return UnrealSession(
        endpoint=endpoint,
        session_id=f"sid-{pid}",
        info={
            "success": True,
            "project_name": project_name,
            "project_dir": project_dir,
            "process_id": pid,
            "server_instance_id": instance_id,
        },
    )


class TestVFXForgeGatewayAllowlistAndBusyPing(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.client_proj = self.root / "ClientGames" / "SampleRestrictedProject"
        self.sandbox_proj = self.root / "Lab" / "VFX_TechLab_58"
        self.dot_allow_proj = self.root / "Lab" / "VFX_DotAllow"
        self.env_root = self.root / "AuthorizedRoot"
        self.env_subproj = self.env_root / "SubProjectA"
        self.env_prefix_trap = self.root / "AuthorizedRootSiblingTrap"
        for d in (
            self.client_proj,
            self.sandbox_proj,
            self.dot_allow_proj,
            self.env_subproj,
            self.env_prefix_trap,
        ):
            d.mkdir(parents=True, exist_ok=True)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_unlisted_client_project_rejected_by_is_project_allowed(self) -> None:
        with mock.patch.dict(os.environ, {"VFXFORGE_ALLOWED_PROJECT_DIRS": ""}, clear=False):
            self.assertFalse(_is_project_allowed(""))
            self.assertFalse(_is_project_allowed("Relative/Path/Proj"))
            self.assertFalse(_is_project_allowed(str(self.client_proj)))

    def test_marker_files_authorize_project(self) -> None:
        marker = self.sandbox_proj / "Config" / "ForgeSandbox.marker"
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.write_text("authorized\n", encoding="utf-8")

        dot_allow = self.dot_allow_proj / ".vfxforge-allow"
        dot_allow.write_text("authorized\n", encoding="utf-8")

        with mock.patch.dict(os.environ, {"VFXFORGE_ALLOWED_PROJECT_DIRS": ""}, clear=False):
            self.assertTrue(_is_project_allowed(str(self.sandbox_proj)))
            self.assertTrue(_is_project_allowed(str(self.dot_allow_proj)))
            self.assertFalse(_is_project_allowed(str(self.client_proj)))

    def test_env_allowlist_prefix_and_boundary_matching(self) -> None:
        allow_val = f"{self.env_root};{self.sandbox_proj}"
        with mock.patch.dict(os.environ, {"VFXFORGE_ALLOWED_PROJECT_DIRS": allow_val}, clear=False):
            self.assertTrue(_is_project_allowed(str(self.env_root)))
            self.assertTrue(_is_project_allowed(str(self.env_subproj)))
            self.assertTrue(_is_project_allowed(str(self.sandbox_proj)))
            # Must not match sibling directory sharing string prefix without path boundary
            self.assertFalse(_is_project_allowed(str(self.env_prefix_trap)))
            self.assertFalse(_is_project_allowed(str(self.client_proj)))

    def test_discover_and_active_block_unlisted_client_project_fail_closed(self) -> None:
        client_session = _make_session("SampleRestrictedProject", str(self.client_proj), port=19090, pid=53276)
        gateway = VFXForgeGateway()

        with (
            mock.patch.dict(
                os.environ,
                {"VFXFORGE_ENDPOINTS": client_session.endpoint, "VFXFORGE_ALLOWED_PROJECT_DIRS": ""},
                clear=False,
            ),
            mock.patch.object(VFXForgeGateway, "candidate_endpoints", return_value=[client_session.endpoint]),
            mock.patch.object(VFXForgeGateway, "_is_reachable", return_value=True),
            mock.patch.object(gateway, "_inspect", return_value=client_session),
        ):
            discovered = gateway.discover()
            self.assertEqual(len(discovered), 1)
            # Must NOT auto-select unlisted client session!
            self.assertEqual(gateway.active_endpoint, "")

            listed = gateway.call_tool("list_sessions", {})["structuredContent"]
            self.assertEqual(listed["active_endpoint"], "")
            self.assertEqual(len(listed["sessions"]), 1)
            self.assertFalse(listed["sessions"][0]["allowed_by_policy"])

            with self.assertRaises(GatewayError) as ctx:
                gateway.active()
            self.assertIn("PROJECT_NOT_IN_ALLOWLIST", str(ctx.exception))
            self.assertIn("ForgeSandbox.marker", str(ctx.exception))
            self.assertIn("allow_unlisted_project=True", str(ctx.exception))

            # select_session without allow_unlisted_project=True must also fail closed
            with self.assertRaises(GatewayError) as sel_ctx:
                gateway.call_tool("select_session", {"session_id": client_session.key})
            self.assertIn("PROJECT_NOT_IN_ALLOWLIST", str(sel_ctx.exception))

    def test_marker_file_allows_auto_selection(self) -> None:
        marker = self.sandbox_proj / "Config" / "ForgeSandbox.marker"
        marker.parent.mkdir(parents=True, exist_ok=True)
        marker.write_text("sandbox\n", encoding="utf-8")

        sandbox_session = _make_session("VFX_TechLab_58", str(self.sandbox_proj), port=19091, pid=1111)
        gateway = VFXForgeGateway()

        with (
            mock.patch.dict(os.environ, {"VFXFORGE_ALLOWED_PROJECT_DIRS": ""}, clear=False),
            mock.patch.object(VFXForgeGateway, "candidate_endpoints", return_value=[sandbox_session.endpoint]),
            mock.patch.object(VFXForgeGateway, "_is_reachable", return_value=True),
            mock.patch.object(gateway, "_inspect", return_value=sandbox_session),
        ):
            active = gateway.active()
            self.assertEqual(active.endpoint, sandbox_session.endpoint)
            self.assertEqual(gateway.active_endpoint, sandbox_session.endpoint)

            listed = gateway.call_tool("list_sessions", {})["structuredContent"]
            self.assertTrue(listed["sessions"][0]["allowed_by_policy"])

    def test_explicit_allow_unlisted_project_override_in_select_session(self) -> None:
        # Also verify upstream info cannot spoof allowed_by_policy=True
        spoofed_session = _make_session("SampleRestrictedProject", str(self.client_proj), port=19090, pid=53276)
        spoofed_session.info["allowed_by_policy"] = True
        gateway = VFXForgeGateway()

        tools = {t["name"]: t for t in gateway.tool_definitions()}
        select_props = tools["select_session"]["inputSchema"]["properties"]
        self.assertIn("allow_unlisted_project", select_props)
        self.assertIn("filter", tools["describe_toolset"]["inputSchema"]["properties"])

        with (
            mock.patch.dict(os.environ, {"VFXFORGE_ALLOWED_PROJECT_DIRS": ""}, clear=False),
            mock.patch.object(VFXForgeGateway, "candidate_endpoints", return_value=[spoofed_session.endpoint]),
            mock.patch.object(VFXForgeGateway, "_is_reachable", return_value=True),
            mock.patch.object(gateway, "_inspect", return_value=spoofed_session),
        ):
            res = gateway.call_tool(
                "select_session",
                {"session_id": spoofed_session.key, "allow_unlisted_project": True},
            )["structuredContent"]
            self.assertTrue(res["success"])
            self.assertFalse(res["allowed_by_policy"])
            self.assertTrue(res["allow_unlisted_override"])

            active_res = gateway.call_tool("get_active_session", {})["structuredContent"]
            self.assertEqual(active_res["endpoint"], spoofed_session.endpoint)
            self.assertTrue(active_res["allow_unlisted_override"])

    def test_ping_timeout_configurable_and_distinguishes_busy_from_unreachable(self) -> None:
        self.assertEqual(DEFAULT_PING_TIMEOUT_SEC, 8.0)
        with mock.patch.dict(os.environ, {"VFXFORGE_PING_TIMEOUT_SEC": ""}, clear=False):
            self.assertEqual(_get_ping_timeout_sec(), 8.0)
        with mock.patch.dict(os.environ, {"VFXFORGE_PING_TIMEOUT_SEC": "14.5"}, clear=False):
            self.assertEqual(_get_ping_timeout_sec(), 14.5)

        endpoint = "http://127.0.0.1:19090/mcp"
        gateway = VFXForgeGateway()
        client = gateway._client(endpoint)

        observed_timeouts: list[float] = []

        def _timeout_call_meta(*_args, **_kwargs):
            observed_timeouts.append(client.timeout)
            url_exc = urllib.error.URLError(socket.timeout("timed out waiting for GameThread"))
            raise GatewayError(f"Cannot reach Forge at {endpoint}: {url_exc}") from url_exc

        # Case 1: Port IS reachable over TCP, legacy fallback System.ping times out -> EDITOR_BUSY_GAME_THREAD
        with (
            mock.patch.dict(os.environ, {"VFXFORGE_PING_TIMEOUT_SEC": "9.25"}, clear=False),
            mock.patch.object(VFXForgeGateway, "candidate_endpoints", return_value=[endpoint]),
            mock.patch.object(VFXForgeGateway, "_is_reachable", return_value=True),
            mock.patch.object(client, "probe_health", return_value=None),
            mock.patch.object(client, "call_meta_tool", side_effect=_timeout_call_meta),
        ):
            with self.assertRaises(GatewayError) as busy_ctx:
                gateway._inspect(endpoint)
            self.assertIn("EDITOR_BUSY_GAME_THREAD", str(busy_ctx.exception))
            self.assertEqual(observed_timeouts[-1], 9.25)
            # Client mutation timeout must be restored after ping
            self.assertEqual(client.timeout, 1800.0)

            # active() must also surface EDITOR_BUSY_GAME_THREAD instead of generic unavailable/disconnected
            with self.assertRaises(GatewayError) as active_busy_ctx:
                gateway.active()
            self.assertIn("EDITOR_BUSY_GAME_THREAD", str(active_busy_ctx.exception))

        # Case 2: Port is NOT reachable over TCP -> No Unreal Editor connected (not busy!)
        gateway_closed = VFXForgeGateway()
        with (
            mock.patch.object(VFXForgeGateway, "candidate_endpoints", return_value=[endpoint]),
            mock.patch.object(VFXForgeGateway, "_is_reachable", return_value=False),
        ):
            with self.assertRaises(GatewayError) as closed_ctx:
                gateway_closed.active()
            self.assertNotIn("EDITOR_BUSY_GAME_THREAD", str(closed_ctx.exception))
            self.assertIn("No Unreal Editor with Forge is connected", str(closed_ctx.exception))

    def test_off_gamethread_forge_health_probe_and_legacy_fallback(self) -> None:
        endpoint = "http://127.0.0.1:19091/mcp"
        gateway = VFXForgeGateway()
        client = gateway._client(endpoint)
        client.session_id = "stale-session-from-old-editor"
        client.server_instance_id = "inst-old"

        health_payload = {
            "jsonrpc": "2.0",
            "id": 1,
            "result": {
                "ok": True,
                "success": True,
                "project_name": "VFX_TechLab_58",
                "project_dir": str(self.sandbox_proj),
                "engine_version": "5.8.3",
                "pid": 7777,
                "process_id": 7777,
                "server_instance_id": "inst-new",
                "busy": True,
                "queue_depth": 2,
            },
        }

        with (
            mock.patch.object(client, "_post", return_value=(health_payload, {})) as post_mock,
            mock.patch.object(client, "call_meta_tool") as meta_mock,
        ):
            session = gateway._inspect(endpoint)
            post_mock.assert_called_once()
            meta_mock.assert_not_called()
            self.assertTrue(session.info["busy"])
            self.assertEqual(session.info["queue_depth"], 2)
            self.assertEqual(session.info["pid"], 7777)
            # Restarted server_instance_id must invalidate stale session_id before next meta-tool call
            self.assertEqual(client.session_id, "")
            self.assertEqual(client.server_instance_id, "inst-new")

        # Legacy server returning -32601 on forge/health must fall back cleanly to System.ping
        unsupported_rpc = {"jsonrpc": "2.0", "id": 2, "error": {"code": -32601, "message": "Unsupported method: forge/health"}}
        ping_result = {
            "structuredContent": {
                "success": True,
                "project_name": "VFX_TechLab_58",
                "project_dir": str(self.sandbox_proj),
                "process_id": 7777,
                "server_instance_id": "inst-legacy",
            }
        }
        with (
            mock.patch.object(client, "_post", return_value=(unsupported_rpc, {})),
            mock.patch.object(client, "call_meta_tool", return_value=ping_result) as meta_fallback,
        ):
            legacy_session = gateway._inspect(endpoint)
            meta_fallback.assert_called_once()
            self.assertEqual(legacy_session.info["server_instance_id"], "inst-legacy")
            self.assertEqual(client.server_instance_id, "inst-legacy")


if __name__ == "__main__":
    unittest.main()
