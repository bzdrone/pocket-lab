#!/usr/bin/env python3
"""Create, copy, and check Pocket Lab guest logins.

Standard library only (Python 3.9+). Mirrors the credential format,
validation rules, proof-of-work algorithm, and HTTP contract in
src/engine/online/credential.cpp and src/engine/online/game_services.cpp.

Never prints refresh tokens or access tokens (docs/ONLINE.md, ON4).
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
from typing import Any, Callable, Dict, Mapping, Optional, Tuple
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parent.parent

CREDENTIAL_HEADER = "pocket-lab-credential 1"
CREDENTIAL_COMMENT = (
    "; Pocket Lab guest sign-in. Anyone holding this file can play as this "
    "player: keep it private."
)
CREDENTIAL_FILENAME = "online-credential"
MAX_CREDENTIAL_BYTES = 4096
MAX_HTTP_BODY_BYTES = 128 * 1024
HTTP_TIMEOUT_SECONDS = 20
DEFAULT_LOCAL_URL = "http://127.0.0.1:8080"
TOKEN_RE = re.compile(r"^[A-Za-z0-9_.-]{1,512}$")
SCENE_URL_RE = re.compile(r'^service_url\s*=\s*"([^"]+)"\s*$')
ENV_LINE_RE = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)=(.*)$")
SUPPORTED_ENV_KEYS = ("PL_RG_HOST", "PL_RG_PORTS", "PL_SAVE_DIR", "PL_LOCAL_URL")


class LoginError(Exception):
    """User-facing error message guaranteed not to contain tokens."""


class ServiceError(LoginError):
    """Error returned by (or while reaching) the game services backend."""

    def __init__(self, message: str, status: int = 0, code: str = "") -> None:
        super().__init__(message)
        self.status = status
        self.code = code


@dataclass
class Credential:
    service_url: str
    player_id: str
    display_name: str
    refresh_token: str


def default_service_url(scene_path: Optional[Path] = None) -> str:
    """Read service_url from scenes/online.scene (single authoritative source)."""
    path = scene_path if scene_path is not None else (ROOT / "scenes" / "online.scene")
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as exc:
        raise LoginError(f"could not read {path}: {exc}") from exc
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith(";"):
            continue
        match = SCENE_URL_RE.match(line)
        if match:
            url = match.group(1)
            if not is_valid_url_text(url):
                raise LoginError(f"invalid service_url in {path}")
            return url
    raise LoginError(f"service_url not found in {path}")


def load_pl_env(
    env_path: Optional[Path] = None,
    base_env: Optional[Mapping[str, str]] = None,
) -> Dict[str, str]:
    """Parse optional local/pl.env for simple KEY=VALUE entries without executing it."""
    source = os.environ if base_env is None else base_env
    merged: Dict[str, str] = dict(source)
    path = env_path if env_path is not None else (ROOT / "local" / "pl.env")
    if not path.is_file():
        return merged
    try:
        content = path.read_text(encoding="utf-8")
    except OSError:
        return merged
    for raw_line in content.splitlines():
        line = raw_line.rstrip("\r").strip()
        if not line or line.startswith("#"):
            continue
        match = ENV_LINE_RE.match(line)
        if not match:
            continue
        key, val = match.group(1), match.group(2).strip()
        if key not in SUPPORTED_ENV_KEYS or key in source:
            continue
        if len(val) >= 2 and val[0] == val[-1] and val[0] in ('"', "'"):
            val = val[1:-1]
        merged[key] = val
    return merged


def default_pc_save_dir(env: Optional[Mapping[str, str]] = None) -> Path:
    """Match default_save_dir() in src/game/main.cpp."""
    cfg = os.environ if env is None else env
    if cfg.get("PL_SAVE_DIR"):
        return Path(cfg["PL_SAVE_DIR"])
    if os.name == "nt":
        appdata = cfg.get("APPDATA")
        if appdata:
            return Path(appdata) / "PocketLab"
    else:
        xdg = cfg.get("XDG_DATA_HOME")
        if xdg:
            return Path(xdg) / "PocketLab"
        home = cfg.get("HOME")
        if home:
            return Path(home) / ".local" / "share" / "PocketLab"
    return Path("save")


def default_handheld_stage_dir(env: Optional[Mapping[str, str]] = None) -> Path:
    """Standard local staging folder for the handheld's own guest sign-in."""
    return default_pc_save_dir(env) / "handheld"


def resolve_ports_dir(
    ports_arg: Optional[str] = None,
    env: Optional[Mapping[str, str]] = None,
) -> Path:
    """Resolve the handheld's Ports directory and verify it exists."""
    cfg = os.environ if env is None else env
    raw = ports_arg or cfg.get("PL_RG_PORTS") or ""
    if not raw and cfg.get("PL_RG_HOST"):
        host = cfg["PL_RG_HOST"]
        if os.name == "nt":
            raw = f"\\\\{host}\\share\\roms\\ports"
        else:
            raw = f"//{host}/share/roms/ports"
    if not raw:
        raise LoginError(
            "set PL_RG_PORTS or PL_RG_HOST in local/pl.env, or pass --ports DIR"
        )
    ports = Path(raw)
    if not ports.is_dir():
        raise LoginError(f"ports directory not found: {ports}")
    return ports


def require_handheld_install(ports: Path) -> Path:
    """Verify Pocket Lab is installed under ports and return its save directory."""
    game_dir = ports / "pocketlab"
    if not (game_dir / "pocket_lab").is_file():
        raise LoginError(
            f"Pocket Lab is not installed in {ports}; run `scripts/pl copy` first."
        )
    return game_dir / "save"


def is_local_service_url(url: str) -> bool:
    return (
        url == "http://127.0.0.1"
        or url == "http://localhost"
        or url.startswith("http://127.0.0.1:")
        or url.startswith("http://localhost:")
    )


def is_allowed_service_url(url: str) -> bool:
    if url.startswith("https://"):
        return len(url) > 8
    return is_local_service_url(url)


def is_valid_token_text(text: str) -> bool:
    return isinstance(text, str) and bool(TOKEN_RE.match(text))


def is_valid_display_text(text: str) -> bool:
    if not isinstance(text, str):
        return False
    encoded = text.encode("utf-8")
    if not encoded or len(encoded) > 64:
        return False
    for b in encoded:
        if b < 0x20 or b == 0x7F:
            return False
    return True


def is_valid_url_text(text: str) -> bool:
    if not isinstance(text, str):
        return False
    if not is_allowed_service_url(text) or len(text) > 256:
        return False
    for ch in text:
        code = ord(ch)
        if code < 0x21 or code > 0x7E:
            return False
    return not text.endswith("/")


def is_valid_credential(cred: Credential) -> bool:
    return (
        is_valid_url_text(cred.service_url)
        and is_valid_token_text(cred.player_id)
        and is_valid_display_text(cred.display_name)
        and is_valid_token_text(cred.refresh_token)
    )


def format_credential(cred: Credential) -> bytes:
    if not is_valid_credential(cred):
        raise LoginError("refusing to write an invalid credential")
    text = (
        f"{CREDENTIAL_HEADER}\n"
        f"{CREDENTIAL_COMMENT}\n"
        f"service = {cred.service_url}\n"
        f"player_id = {cred.player_id}\n"
        f"display_name = {cred.display_name}\n"
        f"refresh_token = {cred.refresh_token}\n"
    )
    return text.encode("utf-8")


def read_credential(path: Path) -> Optional[Credential]:
    """Read and validate a credential file. Returns None if missing or invalid."""
    try:
        with path.open("rb") as fh:
            raw = fh.read(MAX_CREDENTIAL_BYTES + 1)
    except OSError:
        return None
    if len(raw) > MAX_CREDENTIAL_BYTES:
        return None
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError:
        return None

    service_url = ""
    player_id = ""
    display_name = ""
    refresh_token = ""
    header_seen = False

    for raw_line in text.split("\n"):
        line = raw_line[:-1] if raw_line.endswith("\r") else raw_line
        if not line or line.startswith(";"):
            continue
        if not header_seen:
            if line != CREDENTIAL_HEADER:
                return None
            header_seen = True
            continue
        sep = line.find(" = ")
        if sep == -1:
            return None
        key = line[:sep]
        val = line[sep + 3 :]
        if key == "service":
            service_url = val
        elif key == "player_id":
            player_id = val
        elif key == "display_name":
            display_name = val
        elif key == "refresh_token":
            refresh_token = val
        else:
            return None

    if not header_seen:
        return None
    cred = Credential(
        service_url=service_url,
        player_id=player_id,
        display_name=display_name,
        refresh_token=refresh_token,
    )
    if not is_valid_credential(cred):
        return None
    return cred


def write_credential(path: Path, cred: Credential) -> None:
    """Atomically write and byte-verify a credential file."""
    data = format_credential(cred)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.parent / (path.name + ".tmp")
    try:
        with tmp.open("wb") as fh:
            fh.write(data)
            fh.flush()
            os.fsync(fh.fileno())
        if os.name != "nt":
            os.chmod(tmp, 0o600)
        verify = tmp.read_bytes()
        if verify != data:
            raise LoginError(f"verification failed while writing {path}")
        os.replace(tmp, path)
    except Exception:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def _work_bits(prefix: bytes, nonce: int) -> int:
    """Leading zero bits of SHA-256(prefix || big-endian uint64 nonce)."""
    digest = hashlib.sha256(prefix + struct.pack(">Q", nonce)).digest()
    zeros = 0
    for byte in digest:
        if byte:
            return zeros + 8 - byte.bit_length()
        zeros += 8
    return zeros


def has_enough_work(challenge: str, nonce: int, difficulty: int) -> bool:
    if difficulty <= 0:
        return True
    if difficulty > 256:
        return False
    return _work_bits(challenge.encode("utf-8"), nonce) >= difficulty


def solve_challenge(challenge: str, difficulty: int) -> int:
    if difficulty < 0 or difficulty > 32:
        raise ServiceError("the challenge difficulty was not understood")
    prefix = challenge.encode("utf-8")
    nonce = 0
    while _work_bits(prefix, nonce) < difficulty:
        nonce += 1
    return nonce


class _NoRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):  # noqa: ANN001
        return None


_OPENER = urllib.request.build_opener(_NoRedirectHandler())


def _describe_failure(status: int, code: str, message: str) -> str:
    if status == 0:
        return message or "could not reach the service"
    if status == 429:
        return "the service is busy or paused; try later"
    if status == 401:
        return "the sign-in was not accepted"
    if code:
        return code
    return message or f"unexpected reply {status}"


def _read_bounded(stream) -> bytes:  # noqa: ANN001
    data = stream.read(MAX_HTTP_BODY_BYTES + 1)
    if len(data) > MAX_HTTP_BODY_BYTES:
        raise ServiceError("the service reply was too large")
    return data


def _http_call(
    service_url: str,
    method: str,
    path: str,
    *,
    body_obj: Optional[Dict[str, Any]] = None,
    access_token: str = "",
    expected_status: int,
) -> Dict[str, Any]:
    if not is_allowed_service_url(service_url):
        raise ServiceError("the service address is not HTTPS")

    url = service_url.rstrip("/") + path
    headers: Dict[str, str] = {
        "Accept": "application/json",
        "User-Agent": "PocketLab",
    }
    data: Optional[bytes] = None
    if body_obj is not None:
        headers["Content-Type"] = "application/json"
        data = json.dumps(body_obj, separators=(",", ":")).encode("utf-8")
    if access_token:
        headers["Authorization"] = f"Bearer {access_token}"

    req = urllib.request.Request(url, data=data, headers=headers, method=method)
    status = 0
    raw_body = b""
    try:
        with _OPENER.open(req, timeout=HTTP_TIMEOUT_SECONDS) as resp:
            status = int(resp.getcode())
            raw_body = _read_bounded(resp)
    except urllib.error.HTTPError as exc:
        status = int(exc.code)
        try:
            raw_body = _read_bounded(exc)
        except ServiceError:
            raise
        finally:
            exc.close()
        if 300 <= status < 400:
            raise ServiceError("refusing HTTP redirect from service", status=status)
    except urllib.error.URLError as exc:
        raise ServiceError(f"could not reach the service: {exc.reason}") from exc
    except OSError as exc:
        raise ServiceError(f"could not reach the service: {exc}") from exc

    parsed: Optional[Dict[str, Any]] = None
    try:
        obj = json.loads(raw_body.decode("utf-8"))
        if isinstance(obj, dict):
            parsed = obj
    except (UnicodeDecodeError, ValueError):
        parsed = None

    if status != expected_status:
        code = ""
        message = ""
        if parsed and isinstance(parsed.get("error"), dict):
            err = parsed["error"]
            if isinstance(err.get("code"), str):
                code = err["code"]
            if isinstance(err.get("message"), str):
                message = err["message"]
        if not message:
            message = (
                "the service is busy or paused"
                if status == 429
                else f"unexpected reply {status}"
            )
        raise ServiceError(
            _describe_failure(status, code, message), status=status, code=code
        )

    if parsed is None:
        raise ServiceError("the reply was not understood", status=status)
    return parsed


def create_guest(
    service_url: str,
    progress: Optional[Callable[[str], None]] = None,
) -> Credential:
    """Solve the sign-up challenge and create a new guest player."""
    url = service_url.rstrip("/")
    if not is_valid_url_text(url):
        raise ServiceError("the service address must be https:// or localhost http://")
    for attempt in range(2):
        chal = _http_call(url, "GET", "/v1/challenges", expected_status=200)
        challenge = chal.get("challenge")
        difficulty = chal.get("difficulty")
        if (
            not isinstance(challenge, str)
            or not challenge
            or len(challenge) > 512
            or isinstance(difficulty, bool)
            or not isinstance(difficulty, int)
            or difficulty < 0
            or difficulty > 32
        ):
            raise ServiceError("the challenge was not understood")
        if progress:
            progress(f"solving sign-up puzzle (difficulty {difficulty})...")
        nonce = solve_challenge(challenge, difficulty)
        try:
            player = _http_call(
                url,
                "POST",
                "/v1/players",
                body_obj={"challenge": challenge, "nonce": nonce},
                expected_status=201,
            )
        except ServiceError as exc:
            if exc.code == "difficulty_raised" and attempt == 0:
                continue
            raise

        player_id = player.get("player_id")
        display_name = player.get("display_name")
        refresh_token = player.get("refresh_token")
        access_token = player.get("access_token")
        if (
            not isinstance(player_id, str)
            or not isinstance(display_name, str)
            or not isinstance(refresh_token, str)
            or not isinstance(access_token, str)
            or not player_id
            or not refresh_token
            or not access_token
        ):
            raise ServiceError("the new player was not understood")
        cred = Credential(
            service_url=url,
            player_id=player_id,
            display_name=display_name,
            refresh_token=refresh_token,
        )
        if not is_valid_credential(cred):
            raise ServiceError("the new player contained invalid fields")
        return cred

    raise ServiceError("the service kept raising the difficulty; try later")


def check_credential(cred: Credential) -> Tuple[str, str]:
    """Exchange refresh_token for an in-memory access token and fetch GET /v1/me."""
    session = _http_call(
        cred.service_url,
        "POST",
        "/v1/sessions",
        body_obj={"refresh_token": cred.refresh_token},
        expected_status=200,
    )
    access_token = session.get("access_token")
    if not isinstance(access_token, str) or not access_token:
        raise ServiceError("the session was not understood")
    profile = _http_call(
        cred.service_url,
        "GET",
        "/v1/me",
        access_token=access_token,
        expected_status=200,
    )
    player_id = profile.get("player_id")
    display_name = profile.get("display_name")
    if not isinstance(player_id, str) or not player_id:
        raise ServiceError("the profile was not understood")
    if not isinstance(display_name, str):
        display_name = ""
    return player_id, display_name


def _resolve_create_dest(args: argparse.Namespace, env: Mapping[str, str]) -> Path:
    if args.save_dir:
        return Path(args.save_dir) / CREDENTIAL_FILENAME
    if args.target == "pc":
        return default_pc_save_dir(env) / CREDENTIAL_FILENAME
    if args.target == "local-gs":
        profile = args.arg or "client"
        return ROOT / "build" / "local-saves" / profile / CREDENTIAL_FILENAME
    # handheld: stage locally so the Samba share does not need to be online yet.
    return default_handheld_stage_dir(env) / CREDENTIAL_FILENAME


def _resolve_create_url(args: argparse.Namespace, env: Mapping[str, str]) -> str:
    if args.service_url:
        return args.service_url.rstrip("/")
    if args.local_gs or args.target == "local-gs":
        return env.get("PL_LOCAL_URL", DEFAULT_LOCAL_URL).rstrip("/")
    return default_service_url()


def cmd_create(args: argparse.Namespace, env: Mapping[str, str]) -> int:
    if args.target in ("pc", "handheld") and args.arg:
        raise LoginError(f"unexpected argument for create {args.target}: {args.arg}")

    dest = _resolve_create_dest(args, env)
    service_url = _resolve_create_url(args, env)

    existing = read_credential(dest)
    if dest.exists() and not args.replace:
        if existing is not None:
            raise LoginError(
                f"{dest} is already signed in as {existing.display_name} "
                f"({existing.player_id}).\n"
                "Replacing it loses that guest unless another device still has it; "
                "rerun with --replace to overwrite."
            )
        raise LoginError(
            f"{dest} already exists and is not a valid Pocket Lab credential.\n"
            "Rerun with --replace to overwrite."
        )

    cred = create_guest(service_url, progress=lambda msg: print(msg, file=sys.stderr))
    write_credential(dest, cred)

    if args.target == "handheld":
        print(f"Saved handheld sign-in: {cred.display_name} ({cred.player_id}).")
        print(f"Service: {cred.service_url}")
        print(f"Saved:   {dest}")
        print(
            "Next:    run `scripts/pl copy login handheld` when the handheld share is reachable."
        )
        return 0

    label = {
        "pc": "This computer",
        "local-gs": f"Profile '{args.arg or 'client'}'",
    }[args.target]
    print(f"{label} is signed in as {cred.display_name} ({cred.player_id}).")
    print(f"Service: {cred.service_url}")
    print(f"Saved:   {dest}")
    return 0


def cmd_copy(args: argparse.Namespace, env: Mapping[str, str]) -> int:
    source_kind: Optional[str] = None
    ports_pos: Optional[str] = None
    if args.pos1 in ("handheld", "pc"):
        source_kind = args.pos1
        ports_pos = args.pos2
    else:
        ports_pos = args.pos1
        if args.pos2 is not None:
            raise LoginError(f"unexpected argument for copy: {args.pos2}")

    if args.from_dir and source_kind is not None:
        raise LoginError(
            f"cannot combine --from-dir with '{source_kind}'; pick one source"
        )

    if args.from_dir:
        src = Path(args.from_dir) / CREDENTIAL_FILENAME
        if not src.is_file():
            raise LoginError(f"no saved sign-in at {src}.")
    elif source_kind == "handheld":
        src = default_handheld_stage_dir(env) / CREDENTIAL_FILENAME
        if not src.is_file():
            raise LoginError(
                f"no staged handheld sign-in at {src}.\n"
                "Run `scripts/pl create login handheld` first."
            )
    else:
        src = default_pc_save_dir(env) / CREDENTIAL_FILENAME
        if not src.is_file():
            raise LoginError(
                f"no saved sign-in at {src}.\n"
                "Sign in on this computer's ONLINE screen or run `scripts/pl create login pc` first."
            )

    cred = read_credential(src)
    if cred is None:
        raise LoginError(f"{src} is not a valid Pocket Lab sign-in.")

    ports = resolve_ports_dir(args.ports or ports_pos, env)
    dest_dir = require_handheld_install(ports)
    dest = dest_dir / CREDENTIAL_FILENAME

    if dest.exists() and not args.replace:
        old = read_credential(dest)
        if old is None:
            raise LoginError(
                f"{dest} already exists and is not a valid Pocket Lab sign-in.\n"
                "Rerun with --replace to overwrite it."
            )
        if old.player_id != cred.player_id:
            raise LoginError(
                f"the handheld is already signed in as {old.display_name} ({old.player_id}).\n"
                "Replacing it loses that guest unless another device still has it; "
                "rerun with --replace to do so."
            )

    write_credential(dest, cred)
    print(f"The handheld is signed in as {cred.display_name} ({cred.player_id}).")
    print(f"Service: {cred.service_url}")

    pc_cred = read_credential(default_pc_save_dir(env) / CREDENTIAL_FILENAME)
    if pc_cred is not None and pc_cred.player_id == cred.player_id:
        print(
            "Note: PC and handheld now share the same player_id. "
            "For PC-to-handheld multiplayer, give the handheld its own guest with "
            "`scripts/pl create login handheld` and then "
            "`scripts/pl copy login handheld --replace`."
        )
    return 0


def _report_slot(
    label: str, path: Path, check: bool
) -> Tuple[Optional[Credential], bool]:
    if not path.exists():
        print(f"{label}: signed out ({path})")
        return None, False
    cred = read_credential(path)
    if cred is None:
        print(f"{label}: invalid credential file ({path})")
        return None, True

    print(f"{label}: {cred.display_name} ({cred.player_id})")
    print(f"  service: {cred.service_url}")
    print(f"  file:    {path}")

    if not check:
        return cred, False

    try:
        _, remote_name = check_credential(cred)
    except ServiceError as exc:
        print(f"  check:   FAILED ({exc})")
        return cred, True

    if remote_name and remote_name != cred.display_name:
        updated = Credential(
            service_url=cred.service_url,
            player_id=cred.player_id,
            display_name=remote_name,
            refresh_token=cred.refresh_token,
        )
        if is_valid_credential(updated):
            write_credential(path, updated)
            cred = updated
            print(f"  check:   OK (display name updated to {remote_name})")
            return cred, False
    print("  check:   OK")
    return cred, False


def _inspect_logins(
    args: argparse.Namespace, env: Mapping[str, str], *, check: bool
) -> int:
    had_error = False
    pc_cred: Optional[Credential] = None
    staged_cred: Optional[Credential] = None
    hh_cred: Optional[Credential] = None

    # --save-dir stands in for PL_SAVE_DIR, so the staged handheld slot
    # (<save_dir>/handheld) moves with the PC slot.
    if args.save_dir:
        env = {**env, "PL_SAVE_DIR": args.save_dir}

    if args.target in ("all", "pc"):
        pc_dir = default_pc_save_dir(env)
        pc_cred, err = _report_slot("PC", pc_dir / CREDENTIAL_FILENAME, check)
        had_error = had_error or err

    if args.target in ("all", "handheld"):
        staged_path = default_handheld_stage_dir(env) / CREDENTIAL_FILENAME
        if args.target == "handheld" or staged_path.exists():
            staged_cred, err = _report_slot("Handheld (staged)", staged_path, check)
            had_error = had_error or err
        try:
            ports = resolve_ports_dir(args.ports, env)
            hh_path = ports / "pocketlab" / "save" / CREDENTIAL_FILENAME
            hh_cred, err = _report_slot("Handheld (device)", hh_path, check)
            had_error = had_error or err
        except LoginError as exc:
            if args.target == "handheld" and not staged_path.exists():
                raise
            print(f"Handheld (device): unavailable ({exc})")

    if (
        args.target == "all"
        and pc_cred is not None
        and hh_cred is not None
        and pc_cred.player_id == hh_cred.player_id
    ):
        print(
            "Note: PC and handheld share the same player_id; "
            "PC-to-handheld multiplayer requires a separate guest "
            "(`scripts/pl create login handheld` and "
            "`scripts/pl copy login handheld --replace`)."
        )
    if (
        staged_cred is not None
        and hh_cred is not None
        and staged_cred.player_id != hh_cred.player_id
    ):
        print(
            "Note: staged handheld login differs from the handheld device; "
            "sync with `scripts/pl copy login handheld --replace`."
        )
    return 1 if had_error else 0


def cmd_show(args: argparse.Namespace, env: Mapping[str, str]) -> int:
    return _inspect_logins(args, env, check=False)


def cmd_check(args: argparse.Namespace, env: Mapping[str, str]) -> int:
    return _inspect_logins(args, env, check=True)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="online_login.py",
        description="Create, copy, show, and check Pocket Lab guest sign-ins.",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_create = sub.add_parser(
        "create",
        help="Mint a new guest sign-in locally (handheld stages under <save_dir>/handheld).",
    )
    p_create.add_argument(
        "target",
        nargs="?",
        default="handheld",
        choices=("handheld", "pc", "local-gs"),
        help="Where to save the new guest (default: handheld).",
    )
    p_create.add_argument(
        "arg",
        nargs="?",
        default=None,
        help="Profile name for local-gs (default: client).",
    )
    p_create.add_argument("--save-dir", help="Override destination save directory.")
    p_create.add_argument("--service-url", help="Override game services URL.")
    p_create.add_argument(
        "--local-gs",
        action="store_true",
        help="Use PL_LOCAL_URL (default: http://127.0.0.1:8080).",
    )
    p_create.add_argument(
        "--replace",
        action="store_true",
        help="Overwrite an existing saved sign-in.",
    )

    p_copy = sub.add_parser(
        "copy",
        help="Copy a saved sign-in (staged handheld or pc) to the handheld.",
    )
    p_copy.add_argument(
        "pos1",
        nargs="?",
        metavar="[handheld|pc|ports_dir]",
        help="Source (`handheld` staged login, or `pc`), or handheld ports directory.",
    )
    p_copy.add_argument(
        "pos2",
        nargs="?",
        metavar="[ports_dir]",
        help="Handheld ports directory (when source is `handheld` or `pc`).",
    )
    p_copy.add_argument(
        "--from-dir",
        help="Source save directory (cannot be combined with `handheld` or `pc`).",
    )
    p_copy.add_argument("--ports", help="Handheld ports directory.")
    p_copy.add_argument(
        "--replace",
        action="store_true",
        help="Overwrite a sign-in belonging to a different player.",
    )

    p_show = sub.add_parser(
        "show",
        help="Show saved sign-ins locally without contacting the service (never prints tokens).",
    )
    p_show.add_argument(
        "target",
        nargs="?",
        default="all",
        choices=("all", "pc", "handheld"),
        help="Which device to inspect (default: all).",
    )
    p_show.add_argument(
        "--save-dir",
        help="Override this computer's save directory, as PL_SAVE_DIR does "
        "(the staged handheld sign-in is read from DIR/handheld).",
    )
    p_show.add_argument("--ports", help="Handheld ports directory.")

    p_check = sub.add_parser(
        "check",
        help="Verify saved sign-ins against the service and refresh changed display names.",
    )
    p_check.add_argument(
        "target",
        nargs="?",
        default="all",
        choices=("all", "pc", "handheld"),
        help="Which device to verify (default: all).",
    )
    p_check.add_argument(
        "--save-dir",
        help="Override this computer's save directory, as PL_SAVE_DIR does "
        "(the staged handheld sign-in is read from DIR/handheld).",
    )
    p_check.add_argument("--ports", help="Handheld ports directory.")

    return parser


def main(argv: Optional[list[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    env = load_pl_env()
    try:
        if args.command == "create":
            return cmd_create(args, env)
        if args.command == "copy":
            return cmd_copy(args, env)
        if args.command == "show":
            return cmd_show(args, env)
        if args.command == "check":
            return cmd_check(args, env)
        raise LoginError(f"unknown command: {args.command}")
    except LoginError as exc:
        print(f"online_login: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
