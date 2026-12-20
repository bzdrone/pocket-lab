#!/usr/bin/env python3
"""Offline unit tests for scripts/online_login.py.

Uses a local ThreadingHTTPServer on 127.0.0.1:0 and temporary directories.
Never touches the external network or the user's real save directory
(docs/ONLINE.md, ON9).
"""

from __future__ import annotations

import contextlib
import http.server
import io
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))

import online_login  # noqa: E402

SECRET_REFRESH_1 = "p_one.r_secret.REFRESH_TOKEN_NEVER_LOG_111.tag"
SECRET_REFRESH_2 = "p_two.r_secret.REFRESH_TOKEN_NEVER_LOG_222.tag"
SECRET_ACCESS_1 = "eyJ.ACCESS_TOKEN_NEVER_LOG_111.sig"
SECRET_ACCESS_2 = "eyJ.ACCESS_TOKEN_NEVER_LOG_222.sig"


class _MockServiceState:
    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.difficulty = 8
        self.raise_once = False
        self.redirect_challenges = False
        self.next_player_num = 1
        self.players: dict[str, dict[str, str]] = {}
        self.sessions: dict[str, str] = {}
        self.requests: list[tuple[str, str]] = []
        self.reject_refresh = False

    def seed_player(
        self, player_id: str, display_name: str, refresh_token: str
    ) -> None:
        with self.lock:
            self.players[refresh_token] = {
                "player_id": player_id,
                "display_name": display_name,
            }


def _make_handler(state: _MockServiceState):
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, format, *args):  # noqa: A002, ANN001, ANN002
            return

        def _send_json(self, status: int, payload: dict) -> None:
            data = json.dumps(payload).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self) -> None:  # noqa: N802
            with state.lock:
                state.requests.append(("GET", self.path))
                redirect = state.redirect_challenges
                difficulty = state.difficulty
            if self.path == "/v1/challenges":
                if redirect:
                    self.send_response(302)
                    self.send_header("Location", "http://127.0.0.1:9/evil")
                    self.end_headers()
                    return
                self._send_json(
                    200,
                    {
                        "challenge": "1797000120.12.AAAA.BBBB",
                        "difficulty": difficulty,
                        "expires_at": "2099-01-01T00:00:00Z",
                    },
                )
                return
            if self.path == "/v1/me":
                auth = self.headers.get("Authorization", "")
                if not auth.startswith("Bearer "):
                    self._send_json(
                        401,
                        {"error": {"code": "unauthorized", "message": "missing token"}},
                    )
                    return
                token = auth[len("Bearer ") :]
                with state.lock:
                    refresh = state.sessions.get(token)
                    player = state.players.get(refresh) if refresh else None
                if not player:
                    self._send_json(
                        401,
                        {"error": {"code": "unauthorized", "message": "bad token"}},
                    )
                    return
                self._send_json(200, player)
                return
            self._send_json(404, {"error": {"code": "not_found", "message": "nope"}})

        def do_POST(self) -> None:  # noqa: N802
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length) if length else b"{}"
            body = json.loads(raw.decode("utf-8"))
            with state.lock:
                state.requests.append(("POST", self.path))
            if self.path == "/v1/players":
                challenge = body.get("challenge", "")
                nonce = body.get("nonce", -1)
                with state.lock:
                    if state.raise_once:
                        state.raise_once = False
                        state.difficulty = 9
                        self._send_json(
                            400,
                            {
                                "error": {
                                    "code": "difficulty_raised",
                                    "message": "try again",
                                }
                            },
                        )
                        return
                    diff = state.difficulty
                if not isinstance(nonce, int) or not online_login.has_enough_work(
                    challenge, nonce, diff
                ):
                    self._send_json(
                        400,
                        {"error": {"code": "invalid_pow", "message": "bad nonce"}},
                    )
                    return
                with state.lock:
                    num = state.next_player_num
                    state.next_player_num += 1
                    player_id = f"p_{num}"
                    display_name = f"Pilot {1000 + num}"
                    refresh = SECRET_REFRESH_1 if num == 1 else SECRET_REFRESH_2
                    access = SECRET_ACCESS_1 if num == 1 else SECRET_ACCESS_2
                    state.players[refresh] = {
                        "player_id": player_id,
                        "display_name": display_name,
                    }
                    state.sessions[access] = refresh
                self._send_json(
                    201,
                    {
                        "player_id": player_id,
                        "display_name": display_name,
                        "refresh_token": refresh,
                        "access_token": access,
                        "expires_in": 900,
                    },
                )
                return
            if self.path == "/v1/sessions":
                refresh = body.get("refresh_token", "")
                with state.lock:
                    if state.reject_refresh or refresh not in state.players:
                        self._send_json(
                            401,
                            {
                                "error": {
                                    "code": "invalid_refresh_token",
                                    "message": "rejected",
                                }
                            },
                        )
                        return
                    access = (
                        SECRET_ACCESS_1
                        if refresh == SECRET_REFRESH_1
                        else SECRET_ACCESS_2
                    )
                    state.sessions[access] = refresh
                self._send_json(200, {"access_token": access, "expires_in": 900})
                return
            self._send_json(404, {"error": {"code": "not_found", "message": "nope"}})

    return Handler


def _make_handheld(ports: Path) -> Path:
    game_dir = ports / "pocketlab"
    game_dir.mkdir(parents=True, exist_ok=True)
    (game_dir / "pocket_lab").write_bytes(b"fake-binary")
    return game_dir / "save"


def _run_cli(
    argv: list[str], env: dict[str, str], root: Path | None = None
) -> tuple[int, str, str]:
    stdout = io.StringIO()
    stderr = io.StringIO()
    patches = [mock.patch.object(online_login, "load_pl_env", return_value=env)]
    if root is not None:
        patches.append(mock.patch.object(online_login, "ROOT", root))
    with contextlib.ExitStack() as stack:
        for p in patches:
            stack.enter_context(p)
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = online_login.main(argv)
    out = stdout.getvalue()
    err = stderr.getvalue()
    for secret in (
        SECRET_REFRESH_1,
        SECRET_REFRESH_2,
        SECRET_ACCESS_1,
        SECRET_ACCESS_2,
    ):
        assert secret not in out, f"secret leaked to stdout: {out!r}"
        assert secret not in err, f"secret leaked to stderr: {err!r}"
    return code, out, err


class OnlineLoginTests(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.base = Path(self.tmp.name)
        self.pc_save = self.base / "pc-save"
        self.ports = self.base / "ports"
        self.hh_save = _make_handheld(self.ports)
        self.state = _MockServiceState()
        self.server = http.server.ThreadingHTTPServer(
            ("127.0.0.1", 0), _make_handler(self.state)
        )
        port = self.server.server_address[1]
        self.url = f"http://127.0.0.1:{port}"
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.env = {
            "PL_SAVE_DIR": str(self.pc_save),
            "PL_RG_PORTS": str(self.ports),
            "PL_LOCAL_URL": self.url,
        }

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.tmp.cleanup()

    def test_pow_matches_cpp_vectors(self) -> None:
        self.assertEqual(online_login.solve_challenge("1797000120.16.q3abc.Zktag", 16), 23296)
        self.assertEqual(online_login.solve_challenge("1797000120.12.AAAA.BBBB", 12), 15658)
        self.assertEqual(online_login.solve_challenge("x", 8), 183)
        self.assertTrue(online_login.has_enough_work("x", 183, 9))
        self.assertFalse(online_login.has_enough_work("x", 183, 10))
        self.assertFalse(online_login.has_enough_work("x", 182, 8))
        self.assertTrue(online_login.has_enough_work("anything", 0, 0))

    def test_default_service_url_reads_scene(self) -> None:
        url = online_login.default_service_url()
        self.assertTrue(url.startswith("https://"))
        self.assertFalse(url.endswith("/"))

    def test_credential_format_and_validation(self) -> None:
        cred_path = self.base / "cred" / "online-credential"
        cred = online_login.Credential(
            service_url="https://service.test",
            player_id="p_abc",
            display_name="Pilot 4821",
            refresh_token=SECRET_REFRESH_1,
        )
        online_login.write_credential(cred_path, cred)
        expected = (
            "pocket-lab-credential 1\n"
            "; Pocket Lab guest sign-in. Anyone holding this file can play as this "
            "player: keep it private.\n"
            "service = https://service.test\n"
            "player_id = p_abc\n"
            "display_name = Pilot 4821\n"
            f"refresh_token = {SECRET_REFRESH_1}\n"
        ).encode("utf-8")
        self.assertEqual(cred_path.read_bytes(), expected)
        self.assertFalse((cred_path.parent / "online-credential.tmp").exists())
        self.assertEqual(online_login.read_credential(cred_path), cred)

        # Reject invalid fields.
        bad_cases = [
            online_login.Credential("http://service.test", "p_1", "Pilot 1", "tok"),
            online_login.Credential("https://service.test/", "p_1", "Pilot 1", "tok"),
            online_login.Credential("https://service.test", "p_1", "Pilot 1", "has space"),
            online_login.Credential("https://service.test", "p_1", "line\nbreak", "tok"),
        ]
        for bad in bad_cases:
            with self.assertRaises(online_login.LoginError):
                online_login.write_credential(self.base / "bad", bad)

        # Reject unknown key and oversized file.
        unknown = self.base / "unknown"
        unknown.write_bytes(expected + b"extra = value\n")
        self.assertIsNone(online_login.read_credential(unknown))
        oversized = self.base / "oversized"
        oversized.write_bytes(b"pocket-lab-credential 1\n" + b";" * 5000)
        self.assertIsNone(online_login.read_credential(oversized))

    def test_create_handheld_stages_locally_retry_and_replace_guard(self) -> None:
        offline_env = dict(self.env)
        offline_env["PL_RG_PORTS"] = str(self.base / "offline-share")
        stage_path = self.pc_save / "handheld" / "online-credential"

        self.state.raise_once = True
        code, out, err = _run_cli(
            ["create", "handheld", "--service-url", self.url], offline_env
        )
        self.assertEqual(code, 0, err)
        self.assertIn("Pilot 1001", out)
        self.assertIn("copy login handheld", out)
        self.assertFalse((self.pc_save / "online-credential").exists())
        staged = online_login.read_credential(stage_path)
        self.assertIsNotNone(staged)
        assert staged is not None
        self.assertEqual(staged.player_id, "p_1")
        self.assertEqual(staged.service_url, self.url)

        # Without --replace, refuse to overwrite staged guest.
        code, _, err = _run_cli(
            ["create", "handheld", "--service-url", self.url], offline_env
        )
        self.assertNotEqual(code, 0)
        self.assertIn("Pilot 1001", err)

        # With --replace, overwrite with a fresh guest.
        code, out, err = _run_cli(
            ["create", "handheld", "--service-url", self.url, "--replace"], offline_env
        )
        self.assertEqual(code, 0, err)
        self.assertIn("Pilot 1002", out)
        staged = online_login.read_credential(stage_path)
        assert staged is not None
        self.assertEqual(staged.player_id, "p_2")

    def test_copy_handheld_from_stage_and_install_check(self) -> None:
        # Fails cleanly before a handheld login is staged.
        code, _, err = _run_cli(["copy", "handheld"], self.env)
        self.assertNotEqual(code, 0)
        self.assertIn("create login handheld", err)

        # Stage a separate handheld login while PC has its own guest.
        pc_cred = online_login.Credential(self.url, "p_1", "PC Pilot", SECRET_REFRESH_1)
        hh_cred = online_login.Credential(self.url, "p_2", "HH Pilot", SECRET_REFRESH_2)
        online_login.write_credential(self.pc_save / "online-credential", pc_cred)
        stage_path = self.pc_save / "handheld" / "online-credential"
        online_login.write_credential(stage_path, hh_cred)

        # Fails when Pocket Lab is not installed on target ports dir.
        empty_ports = self.base / "empty-ports"
        empty_ports.mkdir()
        code, _, err = _run_cli(["copy", "handheld", str(empty_ports)], self.env)
        self.assertNotEqual(code, 0)
        self.assertIn("not installed", err)

        # Succeeds via positional ports_dir and emits no shared-PC warning.
        env_no_ports = dict(self.env)
        env_no_ports.pop("PL_RG_PORTS")
        code, out, err = _run_cli(["copy", "handheld", str(self.ports)], env_no_ports)
        self.assertEqual(code, 0, err)
        self.assertIn("HH Pilot (p_2)", out)
        self.assertNotIn("share the same player_id", out)
        self.assertEqual(
            (self.hh_save / "online-credential").read_bytes(), stage_path.read_bytes()
        )

    def test_create_local_gs_writes_under_build_local_saves(self) -> None:
        fake_root = self.base / "repo"
        code, out, err = _run_cli(["create", "local-gs", "p2"], self.env, root=fake_root)
        self.assertEqual(code, 0, err)
        saved = fake_root / "build" / "local-saves" / "p2" / "online-credential"
        cred = online_login.read_credential(saved)
        self.assertIsNotNone(cred)
        assert cred is not None
        self.assertEqual(cred.service_url, self.url)
        self.assertIn("Profile 'p2'", out)

    def test_refuses_http_redirect(self) -> None:
        self.state.redirect_challenges = True
        code, _, err = _run_cli(["create", "pc", "--service-url", self.url], self.env)
        self.assertNotEqual(code, 0)
        self.assertIn("redirect", err.lower())
        self.assertFalse((self.pc_save / "online-credential").exists())

    def test_copy_pc_and_default_guards(self) -> None:
        pc_cred = online_login.Credential(self.url, "p_1", "Pilot A", SECRET_REFRESH_1)
        hh_other = online_login.Credential(self.url, "p_2", "Pilot B", SECRET_REFRESH_2)
        online_login.write_credential(self.pc_save / "online-credential", pc_cred)
        online_login.write_credential(self.hh_save / "online-credential", hh_other)

        # Combining explicit source with --from-dir is rejected.
        code, _, err = _run_cli(
            ["copy", "handheld", "--from-dir", str(self.pc_save)], self.env
        )
        self.assertNotEqual(code, 0)
        self.assertIn("--from-dir", err)

        # Different player on handheld is blocked without --replace.
        code, _, err = _run_cli(["copy"], self.env)
        self.assertNotEqual(code, 0)
        self.assertIn("Pilot B", err)

        # --replace with explicit `pc` overwrites and warns about shared player_id.
        code, out, err = _run_cli(["copy", "pc", "--replace"], self.env)
        self.assertEqual(code, 0, err)
        self.assertIn("share the same player_id", out)
        self.assertIn("copy login handheld --replace", out)
        self.assertNotIn("pl login", out)
        self.assertEqual(
            (self.hh_save / "online-credential").read_bytes(),
            (self.pc_save / "online-credential").read_bytes(),
        )

        # Refreshing the same player_id via positional ports_dir succeeds without --replace.
        pc_renamed = online_login.Credential(
            self.url, "p_1", "Pilot A2", SECRET_REFRESH_1
        )
        online_login.write_credential(self.pc_save / "online-credential", pc_renamed)
        env_no_ports = dict(self.env)
        env_no_ports.pop("PL_RG_PORTS")
        code, out, err = _run_cli(["copy", str(self.ports)], env_no_ports)
        self.assertEqual(code, 0, err)
        hh_now = online_login.read_credential(self.hh_save / "online-credential")
        assert hh_now is not None
        self.assertEqual(hh_now.display_name, "Pilot A2")

    def test_copy_refuses_damaged_handheld_file_without_replace(self) -> None:
        pc_cred = online_login.Credential(self.url, "p_1", "Pilot A", SECRET_REFRESH_1)
        online_login.write_credential(self.pc_save / "online-credential", pc_cred)
        dest = self.hh_save / "online-credential"
        self.hh_save.mkdir(parents=True, exist_ok=True)
        damaged = b"pocket-lab-credential 1\nplayer_id = \n"
        dest.write_bytes(damaged)

        code, _, err = _run_cli(["copy"], self.env)
        self.assertNotEqual(code, 0)
        self.assertIn("not a valid Pocket Lab sign-in", err)
        self.assertIn("--replace", err)
        self.assertEqual(dest.read_bytes(), damaged)

        code, out, err = _run_cli(["copy", "--replace"], self.env)
        self.assertEqual(code, 0, err)
        self.assertIn("Pilot A (p_1)", out)
        self.assertEqual(online_login.read_credential(dest), pc_cred)

    def test_show_save_dir_moves_staged_slot(self) -> None:
        other_save = self.base / "other-save"
        pc_cred = online_login.Credential(self.url, "p_1", "Other PC", SECRET_REFRESH_1)
        staged_cred = online_login.Credential(
            self.url, "p_2", "Other Staged", SECRET_REFRESH_2
        )
        online_login.write_credential(other_save / "online-credential", pc_cred)
        online_login.write_credential(
            other_save / "handheld" / "online-credential", staged_cred
        )

        code, out, err = _run_cli(
            ["show", "all", "--save-dir", str(other_save)], self.env
        )
        self.assertEqual(code, 0, err)
        self.assertIn("PC: Other PC (p_1)", out)
        self.assertIn("Handheld (staged): Other Staged (p_2)", out)
        self.assertIn(str(other_save / "handheld"), out)
        self.assertNotIn(str(self.pc_save), out)
        self.assertEqual(self.state.requests, [])

    def test_show_and_check(self) -> None:
        self.state.seed_player("p_1", "Renamed Pilot", SECRET_REFRESH_1)
        self.state.seed_player("p_2", "Staged Pilot Fresh", SECRET_REFRESH_2)
        pc_cred = online_login.Credential(self.url, "p_1", "Old Name", SECRET_REFRESH_1)
        staged_cred = online_login.Credential(
            self.url, "p_2", "Staged Pilot", SECRET_REFRESH_2
        )
        online_login.write_credential(self.pc_save / "online-credential", pc_cred)
        online_login.write_credential(
            self.pc_save / "handheld" / "online-credential", staged_cred
        )
        online_login.write_credential(self.hh_save / "online-credential", pc_cred)

        # show is strictly local (zero HTTP requests) and reports both notes.
        code, out, err = _run_cli(["show"], self.env)
        self.assertEqual(code, 0, err)
        self.assertEqual(self.state.requests, [])
        self.assertIn("PC: Old Name (p_1)", out)
        self.assertIn("Handheld (staged): Staged Pilot (p_2)", out)
        self.assertIn("Handheld (device): Old Name (p_1)", out)
        self.assertIn("share the same player_id", out)
        self.assertIn("staged handheld login differs from the handheld device", out)
        self.assertIn("copy login handheld --replace", out)
        self.assertNotIn("pl login", out)

        # check handheld works even when the Samba share is offline (checks staged).
        offline_env = dict(self.env)
        offline_env["PL_RG_PORTS"] = str(self.base / "offline-share")
        code, out, err = _run_cli(["check", "handheld"], offline_env)
        self.assertEqual(code, 0, err)
        self.assertIn("updated to Staged Pilot Fresh", out)
        self.assertIn("Handheld (device): unavailable", out)
        updated_staged = online_login.read_credential(
            self.pc_save / "handheld" / "online-credential"
        )
        assert updated_staged is not None
        self.assertEqual(updated_staged.display_name, "Staged Pilot Fresh")

        # check pc verifies remotely and updates display_name on disk.
        self.state.requests.clear()
        code, out, err = _run_cli(["check", "pc"], self.env)
        self.assertEqual(code, 0, err)
        self.assertEqual(
            self.state.requests, [("POST", "/v1/sessions"), ("GET", "/v1/me")]
        )
        self.assertIn("updated to Renamed Pilot", out)
        updated = online_login.read_credential(self.pc_save / "online-credential")
        assert updated is not None
        self.assertEqual(updated.display_name, "Renamed Pilot")

        # Rejected token reports failure and keeps the file intact.
        self.state.reject_refresh = True
        code, out, _ = _run_cli(["check", "pc"], self.env)
        self.assertEqual(code, 1)
        self.assertIn("FAILED", out)
        self.assertTrue((self.pc_save / "online-credential").exists())


if __name__ == "__main__":
    unittest.main()
