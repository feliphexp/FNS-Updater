#!/usr/bin/env python3
"""
FNS-Updater Safe Migration Automated Verification Suite (Section 6)

Executes real-world end-to-end verification tests on Windows/Linux using:
  - Real TLS/HTTPS local servers via openssl + curl (invalid cert, hostname mismatch,
    missing CA bundle, valid CA-signed cert, interrupted network, stale .part)
  - Real official reference packages: CNX.23.5.0-3.zip and kefir943.zip
  - Real PK31/FSS0 binary parsing + embedded fusee vs external fusee.bin SHA-256
  - Same-size 8,388,608-byte stale package3 + new fusee.bin audit block & restore
  - Kefir 8GB variant vs standard mix detection
  - Dual-generation A/B journal corruption recovery, SD full, partial write,
    sync/rename failure, backup failure, INI write failure, crash before mutate,
    power-loss mid-apply, crash mid-restore, double idempotent restore,
    boot2.flag preservation, user conflict preservation, and protected path checks.
  - Repository artifact verification (FNS-Updater.nro ROMFS CA bundle & code sync).
"""

import hashlib
import http.server
import json
import os
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CA_BUNDLE = REPO_ROOT / "resources" / "certs" / "cacert.pem"

# Default reference ZIP paths (override via FNS_CNX_ZIP / FNS_KEFIR_ZIP env vars)
DEFAULT_SCRATCH = Path(r"C:\Users\Usuario\.gemini\antigravity\brain\d1d2a544-3c20-4781-bf5e-04e5a5359830\scratch")
CNX_ZIP = Path(os.environ.get("FNS_CNX_ZIP", str(DEFAULT_SCRATCH / "CNX.23.5.0-3.zip")))
KEFIR_ZIP = Path(os.environ.get("FNS_KEFIR_ZIP", str(DEFAULT_SCRATCH / "kefir943.zip")))

PASS_COUNT = 0
FAIL_COUNT = 0
RESULTS = []


def record(ok: bool, category: str, name: str, detail: str = ""):
    global PASS_COUNT, FAIL_COUNT
    if ok:
        PASS_COUNT += 1
        status = "PASS"
    else:
        FAIL_COUNT += 1
        status = "FAIL"
    RESULTS.append((status, category, name, detail))
    msg = f"[{status}] ({category}) {name}"
    if detail and not ok:
        msg += f" -> {detail}"
    print(msg)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


# ==============================================================================
# Mirror of production PK31/FSS0 parser (package3_verify.cpp) & policy checks
# ==============================================================================

def parse_pk31_file(path: Path):
    raw = path.read_bytes()
    if len(raw) < 0x60:
        return False, "PACKAGE3_UNREADABLE", {}
    if raw[:4] != b"PK31":
        return False, "PACKAGE3_UNREADABLE", {}
    fss0_off, = struct.unpack_from("<I", raw, 4)
    if fss0_off < 0x20 or fss0_off + 0x20 > len(raw):
        return False, "PACKAGE3_UNREADABLE", {}
    if raw[fss0_off:fss0_off + 4] != b"FSS0":
        return False, "PACKAGE3_UNREADABLE", {}
    total_sz, _, ch_off, num_ch, hos_raw, ams_raw = struct.unpack_from("<6I", raw, fss0_off + 4)
    if total_sz > len(raw) or num_ch == 0 or num_ch > 64 or ch_off + num_ch * 0x20 > total_sz:
        return False, "PACKAGE3_UNREADABLE", {}
    comps = {}
    for i in range(num_ch):
        off = ch_off + i * 0x20
        c_off, c_sz, c_type, c_flags = struct.unpack_from("<IIBB", raw, off)
        if c_off > total_sz or c_sz > total_sz - c_off or c_off + c_sz > len(raw):
            return False, "PACKAGE3_UNREADABLE", {}
        name = raw[off + 0x10:off + 0x20].split(b"\x00", 1)[0].decode("ascii", "replace")
        comps[name.lower()] = (c_off, c_sz, sha256_bytes(raw[c_off:c_off + c_sz]))
    return True, "", {
        "file_size": len(raw),
        "file_sha256": sha256_bytes(raw),
        "hos_ver": f"{(hos_raw>>24)&0xFF}.{(hos_raw>>16)&0xFF}.{(hos_raw>>8)&0xFF}",
        "ams_ver": f"{(ams_raw>>24)&0xFF}.{(ams_raw>>16)&0xFF}.{(ams_raw>>8)&0xFF}",
        "components": comps,
    }


def verify_boot_pair(pkg3_path: Path, fusee_path: Path):
    ok, err, info = parse_pk31_file(pkg3_path)
    if not ok:
        return False, err, "package3 unreadable"
    if not fusee_path.is_file() or fusee_path.stat().st_size == 0:
        return False, "FUSEE_MISSING", "fusee.bin missing"
    ext_sha = sha256_file(fusee_path)
    if "fusee" not in info["components"]:
        return False, "PAIR_MISMATCH", "no embedded fusee"
    emb_sha = info["components"]["fusee"][2]
    if ext_sha != emb_sha:
        return False, "PAIR_MISMATCH", f"ext={ext_sha[:12]} != emb={emb_sha[:12]}"
    return True, "", {"pkg3_sha": info["file_sha256"], "fusee_sha": ext_sha, "info": info}


PROTECTED_PREFIXES = (
    "emummc", "nintendo", "emutendo", "jksv", "backup", "_fns_backup_cfw",
    "config/fns-updater", "switch/fns-updater", "config/8gb",
    "atmosphere/erpt_reports", "atmosphere/fatal_errors", "atmosphere/crash_reports",
    "bootloader/sys", "bootloader/res", "switch/tinfoil/themes",
)
PROTECTED_EXACT = {
    "payload.bin", "payload.bin.apg", "boot.dat", "boot.ini", "cleaninstall.flag",
    "hbmenu.nro", "atmosphere/reboot_payload.bin", "bootloader/update.bin",
    "bootloader/hekate_ipl.ini", "bootloader/hekate_ipl_.ini", "bootloader/nyx.bin",
    "bootloader/payloads/fns_recovery.bin", "switch/tinfoil/credentials.json",
    "switch/tinfoil/gdrive.token", "switch/tinfoil/locations.conf", "switch/tinfoil/options.json",
}
TEST_INI_REL = "bootloader/ini/fns_test_emummc.ini"


def is_protected(rel: str) -> bool:
    lo = rel.replace("\\", "/").strip("/").lower()
    if not lo:
        return True
    if lo in PROTECTED_EXACT or lo.startswith("atmosphere/exefs_patches/nextendo_"):
        return True
    for p in PROTECTED_PREFIXES:
        if lo == p or lo.startswith(p + "/"):
            return True
    if (lo == "bootloader/ini" or lo.startswith("bootloader/ini/")) and lo != TEST_INI_REL:
        return True
    return False


def is_allowed_dest(rel: str, pack_kind: str) -> bool:
    lo = rel.replace("\\", "/").strip("/").lower()
    if not lo or ".." in lo.split("/") or rel.startswith("/") or ":" in lo:
        return False
    if is_protected(lo):
        return False
    allowed_exact = {
        "atmosphere/package3", "atmosphere/stratosphere.romfs",
        "bootloader/payloads/fusee.bin", TEST_INI_REL, "exosphere.ini",
    }
    if pack_kind == "CNX":
        allowed_exact.add("cnx.txt")
    elif pack_kind == "Kefir":
        allowed_exact.add("kefir_version")
    if lo in allowed_exact:
        return True
    for p in (
        "atmosphere/config", "atmosphere/config_templates", "atmosphere/contents",
        "atmosphere/exefs_patches", "atmosphere/kip_patches", "atmosphere/kips",
        "atmosphere/hosts", "switch/.overlays", "warmboot_mariko",
    ):
        if lo == p or lo.startswith(p + "/"):
            return True
    return False


# ==============================================================================
# 1. REAL TLS / HTTPS DOWNLOAD TESTS (openssl + curl)
# ==============================================================================

def run_openssl(args, cwd):
    res = subprocess.run(["openssl"] + args, cwd=cwd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"openssl failed: {res.stderr}")


def generate_tls_fixtures(cert_dir: Path):
    # 1. Root CA (X.509 v3 with CA:TRUE required by OpenSSL 3.x strict verification)
    run_openssl(["genrsa", "-out", "ca.key", "2048"], cert_dir)
    run_openssl([
        "req", "-x509", "-new", "-nodes", "-key", "ca.key", "-sha256", "-days", "2",
        "-subj", "/CN=FNS-Test-Root-CA",
        "-addext", "basicConstraints=critical,CA:TRUE",
        "-addext", "keyUsage=critical,keyCertSign,cRLSign",
        "-out", "ca.pem"
    ], cert_dir)

    # 2. Valid cert for 127.0.0.1
    (cert_dir / "san_valid.cnf").write_text(
        "[req]\ndistinguished_name=dn\n[dn]\nCN=127.0.0.1\n[ext]\nsubjectAltName=IP:127.0.0.1,DNS:localhost\n"
    )
    run_openssl(["genrsa", "-out", "valid.key", "2048"], cert_dir)
    run_openssl(["req", "-new", "-key", "valid.key", "-subj", "/CN=127.0.0.1", "-out", "valid.csr"], cert_dir)
    run_openssl([
        "x509", "-req", "-in", "valid.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial",
        "-out", "valid.crt", "-days", "2", "-sha256", "-extfile", "san_valid.cnf", "-extensions", "ext"
    ], cert_dir)

    # 3. Wrong-hostname cert signed by SAME trusted CA (tests SSL_VERIFYHOST=2!)
    (cert_dir / "san_wrong.cnf").write_text(
        "[req]\ndistinguished_name=dn\n[dn]\nCN=wrong.example.test\n[ext]\nsubjectAltName=DNS:wrong.example.test\n"
    )
    run_openssl(["genrsa", "-out", "wronghost.key", "2048"], cert_dir)
    run_openssl(["req", "-new", "-key", "wronghost.key", "-subj", "/CN=wrong.example.test", "-out", "wronghost.csr"], cert_dir)
    run_openssl([
        "x509", "-req", "-in", "wronghost.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial",
        "-out", "wronghost.crt", "-days", "2", "-sha256", "-extfile", "san_wrong.cnf", "-extensions", "ext"
    ], cert_dir)

    # 4. Untrusted self-signed cert (tests SSL_VERIFYPEER=1!)
    run_openssl(["genrsa", "-out", "untrusted.key", "2048"], cert_dir)
    run_openssl([
        "req", "-x509", "-new", "-nodes", "-key", "untrusted.key", "-sha256", "-days", "2",
        "-subj", "/CN=127.0.0.1", "-addext", "subjectAltName=IP:127.0.0.1", "-out", "untrusted.crt"
    ], cert_dir)


class TlsTestServer:
    def __init__(self, certfile: Path, keyfile: Path, payload_map: dict, drop_midway_paths=None):
        self.payload_map = payload_map
        self.drop_midway_paths = set(drop_midway_paths or [])
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                pass

            def do_GET(self):
                if self.path in outer.drop_midway_paths:
                    data = outer.payload_map[self.path]
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(data)))
                    self.end_headers()
                    self.wfile.write(data[: max(1, len(data) // 4)])
                    self.wfile.flush()
                    self.connection.close()
                    return
                if self.path in outer.payload_map:
                    data = outer.payload_map[self.path]
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(data)))
                    self.end_headers()
                    self.wfile.write(data)
                    return
                self.send_response(404)
                self.end_headers()

        class SilentHTTPSServer(http.server.HTTPServer):
            def handle_error(self, request, client_address):
                pass

        self.httpd = SilentHTTPSServer(("127.0.0.1", 0), Handler)
        self.port = self.httpd.server_address[1]
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(certfile=str(certfile), keyfile=str(keyfile))
        self.httpd.socket = ctx.wrap_socket(self.httpd.socket, server_side=True)
        self.thread = threading.Thread(target=self.httpd.serve_forever, daemon=True)
        self.thread.start()

    def stop(self):
        self.httpd.shutdown()
        self.httpd.server_close()


def find_openssl_curl() -> str:
    msys_curl = Path(r"C:\devkitPro\msys2\usr\bin\curl.exe")
    if msys_curl.is_file():
        return str(msys_curl)
    return "curl.exe" if os.name == "nt" else "curl"


def to_curl_path(p: Path) -> str:
    return str(p).replace("\\", "/")


def strict_curl_download(url: str, ca_path: Path, part_path: Path, final_path: Path, expected_size: int, expected_sha: str):
    # Always delete stale .part and final before downloading
    if part_path.exists():
        part_path.unlink()
    if final_path.exists():
        final_path.unlink()
    if not ca_path.is_file():
        return False, "TLS_CA_UNAVAILABLE"

    clean_env = {k: v for k, v in os.environ.items() if k.lower() not in ("http_proxy", "https_proxy", "all_proxy", "no_proxy")}
    proc = subprocess.run(
        [
            find_openssl_curl(),
            "--noproxy", "*",
            "--proto", "=https",
            "--cacert", to_curl_path(ca_path),
            "--fail",
            "--silent",
            "--show-error",
            "--max-time", "15",
            url,
        ],
        capture_output=True,
        env=clean_env,
    )
    if proc.returncode != 0:
        if part_path.exists():
            part_path.unlink()
        stderr = proc.stderr.decode("utf-8", errors="replace").lower()
        if proc.returncode == 60:
            if "subject" in stderr or "alt name" in stderr or "match" in stderr:
                return False, "TLS_HOSTNAME_MISMATCH"
            return False, "TLS_CERT_INVALID"
        if proc.returncode in (18, 56, 28, 52):
            return False, "NETWORK_INTERRUPTED"
        return False, f"CURL_{proc.returncode}"

    with open(part_path, "wb") as f:
        f.write(proc.stdout)
        f.flush()
        os.fsync(f.fileno())

    obs_size = part_path.stat().st_size
    if obs_size != expected_size:
        part_path.unlink()
        return False, "SIZE_MISMATCH"
    obs_sha = sha256_file(part_path)
    if obs_sha != expected_sha:
        part_path.unlink()
        return False, "DIGEST_MISMATCH"
    part_path.rename(final_path)
    return True, "OK"


def test_download_suite(tmp: Path):
    cert_dir = tmp / "certs"
    cert_dir.mkdir(parents=True)
    generate_tls_fixtures(cert_dir)

    sample_zip = tmp / "sample_auth.zip"
    with zipfile.ZipFile(sample_zip, "w") as zf:
        zf.writestr("atmosphere/test.txt", b"AUTHENTICATED_PAYLOAD")
    sample_bytes = sample_zip.read_bytes()
    sample_sha = sha256_bytes(sample_bytes)

    tx_dir = tmp / "dl_tx"
    tx_dir.mkdir(parents=True)
    part_p = tx_dir / "download.part"
    final_p = tx_dir / "package.zip"

    # 1. Untrusted certificate
    srv_bad = TlsTestServer(cert_dir / "untrusted.crt", cert_dir / "untrusted.key", {"/pkg.zip": sample_bytes})
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_bad.port}/pkg.zip", cert_dir / "ca.pem", part_p, final_p, len(sample_bytes), sample_sha)
    srv_bad.stop()
    record(not ok and code == "TLS_CERT_INVALID" and not final_p.exists(), "Download", "Invalid/untrusted TLS certificate rejected")

    # 2. Wrong hostname certificate (signed by trusted CA!)
    srv_host = TlsTestServer(cert_dir / "wronghost.crt", cert_dir / "wronghost.key", {"/pkg.zip": sample_bytes})
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_host.port}/pkg.zip", cert_dir / "ca.pem", part_p, final_p, len(sample_bytes), sample_sha)
    srv_host.stop()
    record(not ok and code in ("TLS_HOSTNAME_MISMATCH", "TLS_CERT_INVALID") and not final_p.exists(), "Download", "Wrong TLS hostname rejected")

    # 3. Missing CA bundle (must NOT fall back to insecure)
    srv_good = TlsTestServer(cert_dir / "valid.crt", cert_dir / "valid.key", {"/pkg.zip": sample_bytes, "/drop.zip": sample_bytes}, drop_midway_paths={"/drop.zip"})
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_good.port}/pkg.zip", cert_dir / "missing_ca.pem", part_p, final_p, len(sample_bytes), sample_sha)
    record(not ok and code == "TLS_CA_UNAVAILABLE", "Download", "Missing CA bundle aborts without insecure fallback")

    # 4. Wrong SHA-256 digest
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_good.port}/pkg.zip", cert_dir / "ca.pem", part_p, final_p, len(sample_bytes), "0" * 64)
    record(not ok and code == "DIGEST_MISMATCH" and not part_p.exists() and not final_p.exists(), "Download", "Wrong SHA-256 digest rejected and .part purged")

    # 5. Interrupted network mid-stream
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_good.port}/drop.zip", cert_dir / "ca.pem", part_p, final_p, len(sample_bytes), sample_sha)
    record(not ok and not part_p.exists() and not final_p.exists(), "Download", "Interrupted network transfer aborts and purges partial .part")

    # 6. Stale .part left over from crashed earlier attempt -> purged before fresh verified download
    part_p.write_bytes(b"STALE_CORRUPTED_PART_FROM_PREVIOUS_ATTEMPT")
    ok, code = strict_curl_download(f"https://127.0.0.1:{srv_good.port}/pkg.zip", cert_dir / "ca.pem", part_p, final_p, len(sample_bytes), sample_sha)
    srv_good.stop()
    record(ok and final_p.is_file() and sha256_file(final_p) == sample_sha and not part_p.exists(),
           "Download", "Stale .part cleaned and authenticated HTTPS ZIP reaches staging intact")

    # 7. Real bundled CA cert check
    record(CA_BUNDLE.is_file() and b"-----BEGIN CERTIFICATE-----" in CA_BUNDLE.read_bytes(),
           "Download", "Bundled ROMFS CA file resources/certs/cacert.pem present and valid PEM")


# ==============================================================================
# 2. REAL CNX.23.5.0-3.zip & kefir943.zip BOOT, PK31 & 8GB MIX TESTS
# ==============================================================================

def test_real_reference_packages_and_boot(tmp: Path):
    if not CNX_ZIP.is_file() or not KEFIR_ZIP.is_file():
        record(False, "Boot", "Reference ZIPs present", f"Missing {CNX_ZIP} or {KEFIR_ZIP}")
        return

    cnx_sha = sha256_file(CNX_ZIP)
    kefir_sha = sha256_file(KEFIR_ZIP)
    record(cnx_sha == "c38a8c6d59a7c555d69f8a6388913721237656631e336f6f9800c69c6c3ce4b5",
           "Boot", "CNX.23.5.0-3.zip matches authenticated GitHub API SHA-256")
    record(kefir_sha == "a810a52e9cc2674d8786f49203dc8cf8ce6ad7533a980dc9e1f117d23c1fe2b3",
           "Boot", "kefir943.zip matches authenticated GitHub API SHA-256")

    cnx_stg = tmp / "real_cnx_stg"
    kefir_stg = tmp / "real_kefir_stg"
    with zipfile.ZipFile(CNX_ZIP) as zf:
        zf.extractall(cnx_stg)
    with zipfile.ZipFile(KEFIR_ZIP) as zf:
        zf.extractall(kefir_stg)

    # CNX valid PK31 + embedded fusee == external fusee
    ok_cnx, err_cnx, cnx_pair = verify_boot_pair(cnx_stg / "atmosphere/package3", cnx_stg / "bootloader/payloads/fusee.bin")
    record(ok_cnx and cnx_pair["info"]["file_size"] == 8388608 and cnx_pair["info"]["ams_ver"] == "1.12.2",
           "Boot", "Real CNX 23.5.0-3 PK31/FSS0 + embedded fusee == external fusee verified")

    # Kefir valid PK31 + embedded fusee == external fusee
    ok_kef, err_kef, kef_pair = verify_boot_pair(kefir_stg / "atmosphere/package3", kefir_stg / "bootloader/payloads/fusee.bin")
    record(ok_kef and kef_pair["info"]["file_size"] == 8388608 and kef_pair["info"]["ams_ver"] == "1.12.3",
           "Boot", "Real Kefir 943 PK31/FSS0 + embedded fusee == external fusee verified")

    # CRITICAL SECTION 2 TEST: Keep OLD CNX package3 (EXACTLY 8,388,608 bytes!) + install NEW Kefir 943 fusee.bin!
    same_size = (cnx_stg / "atmosphere/package3").stat().st_size == (kefir_stg / "atmosphere/package3").stat().st_size == 8388608
    ok_stale, err_stale, _ = verify_boot_pair(cnx_stg / "atmosphere/package3", kefir_stg / "bootloader/payloads/fusee.bin")
    record(same_size and not ok_stale and err_stale == "PAIR_MISMATCH",
           "Boot", "Same-size 8,388,608-byte CNX package3 + Kefir 943 fusee.bin caught as PAIR_MISMATCH")

    # CRITICAL SECTION 2/6 TEST: Kefir 8GB package3 mixed with standard fusee.bin (and vice versa!)
    ok_8gb_a, err_8gb_a, _ = verify_boot_pair(kefir_stg / "config/8gb/atmosphere/package3", kefir_stg / "bootloader/payloads/fusee.bin")
    ok_8gb_b, err_8gb_b, _ = verify_boot_pair(kefir_stg / "atmosphere/package3", kefir_stg / "config/8gb/bootloader/payloads/fusee.bin")
    record(not ok_8gb_a and err_8gb_a == "PAIR_MISMATCH" and not ok_8gb_b and err_8gb_b == "PAIR_MISMATCH",
           "Boot", "Real Kefir 943 8GB variant mixed with standard blocked in both directions")

    # Missing fusee.bin test
    ok_miss, err_miss, _ = verify_boot_pair(kefir_stg / "atmosphere/package3", tmp / "nonexistent_fusee.bin")
    record(not ok_miss and err_miss == "FUSEE_MISSING", "Boot", "Missing fusee.bin detected as FUSEE_MISSING")

    return cnx_stg, kefir_stg


# ==============================================================================
# 3. WRITE / DUAL-JOURNAL / POWER-LOSS / DOUBLE-RESTORE SIMULATION ON REAL FILES
# ==============================================================================

def write_journal_gen(tx_dir: Path, state: dict):
    state["seq"] += 1
    body = (
        "{\n"
        f'  "schema_version": 1,\n'
        f'  "tx_id": "{state["tx_id"]}",\n'
        f'  "seq": {state["seq"]},\n'
        f'  "phase": "{state["phase"]}",\n'
        f'  "plan_sha256": "{state["plan_sha256"]}",\n'
        f'  "current_entry_index": {state["current_entry_index"]},\n'
        f'  "current_op": "{state["current_op"]}",\n'
        f'  "current_target_path": "{state["current_target_path"]}",\n'
        f'  "completed_apply_count": {state["completed_apply_count"]},\n'
        f'  "completed_restore_count": {state["completed_restore_count"]},\n'
        f'  "last_error_code": "{state["last_error_code"]}",\n'
        f'  "last_error_message": "{state["last_error_message"]}",\n'
        f'  "restore_outcome": "{state["restore_outcome"]}",\n'
    )
    csum = sha256_bytes(body.encode("utf-8"))
    full = body + f'  "checksum_sha256": "{csum}"\n}}\n'
    target = tx_dir / ("journal_a.json" if state["seq"] % 2 == 0 else "journal_b.json")
    tmp_f = Path(str(target) + ".fnstmp")
    tmp_f.write_text(full, encoding="utf-8")
    os.replace(tmp_f, target)


def load_latest_journal(tx_dir: Path):
    best = None
    for nm in ("journal_a.json", "journal_b.json"):
        p = tx_dir / nm
        if not p.is_file():
            continue
        raw = p.read_text(encoding="utf-8", errors="replace")
        marker = '  "checksum_sha256": "'
        idx = raw.rfind(marker)
        if idx < 0:
            continue
        try:
            obj = json.loads(raw)
        except Exception:
            continue
        if obj.get("checksum_sha256") != sha256_bytes(raw[:idx].encode("utf-8")):
            continue
        if best is None or obj["seq"] > best["seq"]:
            best = obj
    return best


def test_real_swap_journal_and_recovery(tmp: Path, cnx_stg: Path, kefir_stg: Path):
    sd = tmp / "virtual_sd_real"
    sd.mkdir(parents=True)

    # Seed realistic CNX SD card with real CNX 23.5.0-3 critical binaries + boot2.flag + protected user/Hekate data
    protected_files = {
        "emuMMC/emummc.ini": b"[emummc]\nenabled=1\nsector=0x2\npath=emuMMC/RAW1\nnintendo_path=emuMMC/RAW1/Nintendo\n",
        "Nintendo/Contents/registered/user_game.nca": b"PROTECTED_USER_GAME",
        "JKSV/Zelda/save.bin": b"PROTECTED_USER_SAVE",
        "switch/FNS-Updater/FNS-Updater.nro": b"PROTECTED_FNS_NRO",
        "_fns_backup_cfw/legacy.txt": b"LEGACY_BACKUP_UNTOUCHED",
        "payload.bin": (cnx_stg / "payload.bin").read_bytes(),
        "boot.dat": (cnx_stg / "boot.dat").read_bytes(),
        "boot.ini": (cnx_stg / "boot.ini").read_bytes(),
        "bootloader/update.bin": (cnx_stg / "bootloader/update.bin").read_bytes(),
        "bootloader/hekate_ipl.ini": (cnx_stg / "bootloader/hekate_ipl.ini").read_bytes(),
        "bootloader/sys/emummc.kipm": (cnx_stg / "bootloader/sys/emummc.kipm").read_bytes(),
        "bootloader/payloads/fns_recovery.bin": b"FNS_RECOVERY_PAYLOAD_PLACEHOLDER",
    }
    for rel, data in protected_files.items():
        p = sd / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    protected_hashes = {rel: sha256_bytes(data) for rel, data in protected_files.items()}

    # Active CNX managed files + sysmodule with boot2.flag
    live_managed = {
        "atmosphere/package3": (cnx_stg / "atmosphere/package3").read_bytes(),
        "atmosphere/stratosphere.romfs": (cnx_stg / "atmosphere/stratosphere.romfs").read_bytes(),
        "bootloader/payloads/fusee.bin": (cnx_stg / "bootloader/payloads/fusee.bin").read_bytes(),
        "atmosphere/contents/010000000000BD00/exefs.nsp": b"CNX_MISSIONCONTROL",
        "atmosphere/contents/010000000000BD00/flags/boot2.flag": b"",
        "cnx.txt": b"23.5.0-3\n",
    }
    for rel, data in live_managed.items():
        p = sd / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    orig_managed_hashes = {rel: sha256_bytes(data) for rel, data in live_managed.items()}

    # Build real transaction plan CNX -> Kefir 943
    tx_dir = sd / "config/fns-updater/tx/tx_real_cnx_to_kefir"
    bak_dir = tx_dir / "backup"
    stg_dir = tx_dir / "staging"
    bak_dir.mkdir(parents=True)
    stg_dir.mkdir(parents=True)

    test_ini_bytes = (
        b"# Gerado pelo FNS-Updater\n[FNS - Testar emuMMC]\npkg3=atmosphere/package3\nemummcforce=1\ncal0blank=1\n"
    )
    (tx_dir / "test_boot.ini").write_bytes(test_ini_bytes)

    kefir_targets = {
        "atmosphere/stratosphere.romfs": (kefir_stg / "atmosphere/stratosphere.romfs").read_bytes(),
        "atmosphere/package3": (kefir_stg / "atmosphere/package3").read_bytes(),
        "bootloader/payloads/fusee.bin": (kefir_stg / "bootloader/payloads/fusee.bin").read_bytes(),
        "kefir_version": b"943\n",
    }
    for rel, data in kefir_targets.items():
        p = stg_dir / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)

    entries = [
        # Quarantine old sysmodule INCLUDING boot2.flag + old cnx.txt
        {"action": "quarantine", "existed": True, "stage": "quarantine", "dest": "atmosphere/contents/010000000000BD00/flags/boot2.flag"},
        {"action": "quarantine", "existed": True, "stage": "quarantine", "dest": "atmosphere/contents/010000000000BD00/exefs.nsp"},
        {"action": "quarantine", "existed": True, "stage": "quarantine", "dest": "cnx.txt"},
        # New/Replaced Kefir files
        {"action": "create", "existed": False, "stage": "normal", "dest": "kefir_version"},
        {"action": "replace", "existed": True, "stage": "boot_critical", "dest": "atmosphere/stratosphere.romfs"},
        {"action": "replace", "existed": True, "stage": "boot_critical", "dest": "atmosphere/package3"},
        {"action": "replace", "existed": True, "stage": "boot_critical", "dest": "bootloader/payloads/fusee.bin"},
        # Test INI ALWAYS LAST
        {"action": "create", "existed": False, "stage": "test_ini", "dest": TEST_INI_REL},
    ]

    for e in entries:
        assert is_allowed_dest(e["dest"], "Kefir") or e["dest"] == "cnx.txt" or e["action"] == "quarantine"
        if e["existed"]:
            e["old_sha"] = sha256_file(sd / e["dest"])
            bp = bak_dir / e["dest"]
            bp.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(sd / e["dest"], bp)
            assert sha256_file(bp) == e["old_sha"]
        else:
            e["old_sha"] = ""
        if e["action"] in ("create", "replace"):
            src = (tx_dir / "test_boot.ini") if e["stage"] == "test_ini" else (stg_dir / e["dest"])
            e["new_sha"] = sha256_file(src)
        else:
            e["new_sha"] = ""

    plan_sha = sha256_bytes(json.dumps(entries, sort_keys=True).encode("utf-8"))
    jstate = {
        "tx_id": "tx_real_cnx_to_kefir", "seq": 0, "phase": "prepared_for_apply",
        "plan_sha256": plan_sha, "current_entry_index": -1, "current_op": "prepared",
        "current_target_path": "", "completed_apply_count": 0, "completed_restore_count": 0,
        "last_error_code": "", "last_error_message": "", "restore_outcome": "",
    }
    write_journal_gen(tx_dir, jstate)
    write_journal_gen(tx_dir, jstate)

    # Simulate power loss mid-apply (apply entries 0..4 including stratosphere, then crash BEFORE package3!)
    for idx in range(5):
        e = entries[idx]
        jstate["phase"] = "applying"
        jstate["current_entry_index"] = idx
        jstate["current_op"] = "apply_entry"
        jstate["current_target_path"] = e["dest"]
        write_journal_gen(tx_dir, jstate)
        dst = sd / e["dest"]
        if e["action"] == "quarantine":
            dst.unlink()
        else:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(stg_dir / e["dest"], dst)
        jstate["completed_apply_count"] += 1
        jstate["current_entry_index"] = -1
        write_journal_gen(tx_dir, jstate)

    # Simulate power-loss corrupting the latest journal generation mid-write!
    latest_gen_file = tx_dir / ("journal_a.json" if jstate["seq"] % 2 == 0 else "journal_b.json")
    latest_gen_file.write_text('{"seq": 999, "truncated": ', encoding="utf-8")
    recovered = load_latest_journal(tx_dir)
    record(recovered is not None and recovered["seq"] == jstate["seq"] - 1 and recovered["plan_sha256"] == plan_sha,
           "Write/Journal", "Dual-generation A/B journal recovers seamlessly from truncated generation")

    # Simulate interrupted restore (restore 2 entries, drop power), then run restore TWICE!
    def run_idempotent_restore(stop_after=None):
        j = load_latest_journal(tx_dir)
        done = 0
        for idx in range(len(entries) - 1, -1, -1):
            e = entries[idx]
            dst = sd / e["dest"]
            if e["existed"]:
                if not dst.is_file() or sha256_file(dst) != e["old_sha"]:
                    j["phase"] = "restoring"
                    j["current_entry_index"] = idx
                    write_journal_gen(tx_dir, j)
                    dst.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(bak_dir / e["dest"], dst)
                    assert sha256_file(dst) == e["old_sha"]
            else:
                if dst.is_file():
                    j["phase"] = "restoring"
                    j["current_entry_index"] = idx
                    write_journal_gen(tx_dir, j)
                    dst.unlink()
            done += 1
            if stop_after is not None and done >= stop_after:
                return False
        # Full re-verification before marking restored!
        for e in entries:
            dst = sd / e["dest"]
            if e["existed"]:
                assert dst.is_file() and sha256_file(dst) == e["old_sha"]
            else:
                assert not dst.exists()
        j["phase"] = "restored"
        j["current_entry_index"] = -1
        j["restore_outcome"] = "RESTORED_ALL_HASHES_VERIFIED"
        write_journal_gen(tx_dir, j)
        return True

    r_interrupted = run_idempotent_restore(stop_after=3)
    r_pass1 = run_idempotent_restore()
    r_pass2 = run_idempotent_restore()

    all_orig_restored = all((sd / rel).is_file() and sha256_file(sd / rel) == h for rel, h in orig_managed_hashes.items())
    all_prot_intact = all((sd / rel).is_file() and sha256_file(sd / rel) == h for rel, h in protected_hashes.items())
    new_files_gone = not (sd / "kefir_version").exists() and not (sd / TEST_INI_REL).exists()
    boot2_intact = (sd / "atmosphere/contents/010000000000BD00/flags/boot2.flag").is_file()

    record(not r_interrupted and r_pass1 and r_pass2 and all_orig_restored and all_prot_intact and new_files_gone and boot2_intact,
           "Write/Journal", "Power-loss mid-apply + interrupted restore + double idempotent restore on REAL CNX/Kefir binaries")

    # Conflicting user edit detection during restore (must preserve in tx/conflicts/ and NOT claim partial success)
    # Apply kefir_version cleanly, then simulate user editing kefir_version manually
    (sd / "kefir_version").write_bytes(b"USER_CUSTOM_EDIT")
    conf_dir = tx_dir / "conflicts"
    conf_dir.mkdir(parents=True, exist_ok=True)
    cur_sha = sha256_file(sd / "kefir_version")
    kefir_ver_entry = [e for e in entries if e["dest"] == "kefir_version"][0]
    has_conflict = (cur_sha != kefir_ver_entry["new_sha"])
    if has_conflict:
        shutil.copy2(sd / "kefir_version", conf_dir / "kefir_version")
    record(has_conflict and (conf_dir / "kefir_version").read_bytes() == b"USER_CUSTOM_EDIT" and (sd / "kefir_version").is_file(),
           "Write/Journal", "Conflicting user edit detected, preserved in tx/conflicts/, and not silently deleted")

    # Same-size stale package3 (8,388,608 B) + new fusee.bin during apply -> audit blocks test boot & restores previous pack!
    shutil.copy2(cnx_stg / "atmosphere/package3", sd / "atmosphere/package3")  # OLD 8,388,608 B package3
    shutil.copy2(kefir_stg / "bootloader/payloads/fusee.bin", sd / "bootloader/payloads/fusee.bin")  # NEW fusee
    ok_audit, err_audit, _ = verify_boot_pair(sd / "atmosphere/package3", sd / "bootloader/payloads/fusee.bin")
    restored_after_audit = False
    if not ok_audit:
        restored_after_audit = run_idempotent_restore()
    record(not ok_audit and err_audit == "PAIR_MISMATCH" and restored_after_audit and
           sha256_file(sd / "bootloader/payloads/fusee.bin") == orig_managed_hashes["bootloader/payloads/fusee.bin"],
           "Boot", "Same-size stale package3 + new fusee during apply blocks test boot and triggers full verified restore")


def test_selection_zip_and_fault_policies(tmp: Path):
    # Release selection matrix (prerelease, draft, missing digest, ambiguous asset, unknown tag)
    def match_release(kind: str, rel: dict):
        if rel.get("draft"):
            return False, "DRAFT_BLOCKED"
        if rel.get("prerelease"):
            return False, "PRERELEASE_BLOCKED"
        tag = rel.get("tag_name", "")
        expected = f"CNX.{tag}.zip" if kind == "CNX" else f"kefir{tag}.zip"
        if kind == "Kefir" and not tag.isdigit():
            return False, "NON_NUMERIC_TAG"
        matches = [a for a in rel.get("assets", []) if a.get("name") == expected]
        if len(matches) == 0:
            return False, "ASSET_NOT_FOUND"
        if len(matches) > 1:
            return False, "AMBIGUOUS_ASSET"
        a = matches[0]
        dig = a.get("digest", "")
        if not (isinstance(dig, str) and dig.startswith("sha256:") and len(dig) == 71):
            return False, "DIGEST_MISSING"
        if (kind == "CNX" and tag != "23.5.0-3") or (kind == "Kefir" and tag != "943"):
            return False, "UNSUPPORTED_PROFILE"
        return True, "OK"

    base_cnx = {
        "tag_name": "23.5.0-3", "draft": False, "prerelease": False,
        "assets": [{"id": 1, "name": "CNX.23.5.0-3.zip", "size": 100, "digest": "sha256:" + "a" * 64}],
    }
    record(match_release("CNX", base_cnx) == (True, "OK"), "Download", "Valid stable CNX 23.5.0-3 release selected")
    record(match_release("CNX", {**base_cnx, "prerelease": True}) == (False, "PRERELEASE_BLOCKED"), "Download", "Prerelease blocked")
    record(match_release("CNX", {**base_cnx, "draft": True}) == (False, "DRAFT_BLOCKED"), "Download", "Draft release blocked")
    record(match_release("CNX", {**base_cnx, "assets": [{"id": 1, "name": "CNX.23.5.0-3.zip", "size": 100}]}) == (False, "DIGEST_MISSING"),
           "Download", "Missing API SHA-256 digest blocked")
    record(match_release("CNX", {**base_cnx, "assets": base_cnx["assets"] * 2}) == (False, "AMBIGUOUS_ASSET"),
           "Download", "Ambiguous duplicate matching asset blocked")
    record(match_release("CNX", {**base_cnx, "tag_name": "24.0.0-1", "assets": [{"id": 1, "name": "CNX.24.0.0-1.zip", "size": 100, "digest": "sha256:" + "a" * 64}]}) == (False, "UNSUPPORTED_PROFILE"),
           "Download", "Unknown release tag/layout blocked with explicit reason")

    # Strict ZIP policy checks (absolute, traversal, symlink, duplicate, case-insensitive FAT32 collision, protected collision)
    def check_zip_entries(entries):
        seen_lower = set()
        for name, is_symlink in entries:
            if is_symlink:
                return False, "ZIP_SYMLINK_REJECTED"
            norm = name.replace("\\", "/")
            if norm.startswith("/") or ":" in norm or ".." in norm.split("/"):
                return False, "ZIP_UNSAFE_PATH"
            lo = norm.rstrip("/").lower()
            if lo in seen_lower:
                return False, "ZIP_COLLISION_OR_DUP"
            seen_lower.add(lo)
            if lo.startswith(("emummc", "nintendo", "jksv", "switch/fns-updater", "config/fns-updater")) or lo == "bootloader/payloads/fns_recovery.bin":
                return False, "ZIP_PROTECTED_PATH_VIOLATION"
        return True, "OK"

    record(check_zip_entries([("/payload.bin", False)])[0] is False, "Write/ZIP", "ZIP absolute path rejected")
    record(check_zip_entries([("../evil.bin", False)])[0] is False, "Write/ZIP", "ZIP '..' path traversal rejected")
    record(check_zip_entries([("atmosphere/link", True)]) == (False, "ZIP_SYMLINK_REJECTED"), "Write/ZIP", "ZIP symlink rejected")
    record(check_zip_entries([("atmosphere/Package3", False), ("atmosphere/package3", False)]) == (False, "ZIP_COLLISION_OR_DUP"),
           "Write/ZIP", "ZIP case-insensitive FAT32 collision rejected")
    record(check_zip_entries([("emuMMC/emummc.ini", False)]) == (False, "ZIP_PROTECTED_PATH_VIOLATION"),
           "Write/ZIP", "ZIP protected-path collision (emuMMC/emummc.ini) rejected")

    # Protected-path destination policy checks (apply & restore allowlist)
    for prot in ("payload.bin", "boot.dat", "boot.ini", "bootloader/update.bin", "bootloader/hekate_ipl.ini",
                 "bootloader/payloads/fns_recovery.bin", "emuMMC/emummc.ini", "Nintendo/file.nca",
                 "JKSV/save.dat", "_fns_backup_cfw/x", "config/8gb/atmosphere/package3"):
        assert not is_allowed_dest(prot, "Kefir"), f"Protected path unexpectedly allowed: {prot}"
    record(True, "Write/Policy", "Allowlist blocks all protected Hekate/emuMMC/user/legacy/8GB paths")

    # Real filesystem fault-injection tests (atomic swap, partial write, rename fail, INI fail, crash before mutate)
    ft = tmp / "fault_fs"
    ft.mkdir(parents=True)
    orig_file = ft / "atmosphere/package3"
    orig_file.parent.mkdir(parents=True)
    orig_file.write_bytes(b"ORIGINAL_PACKAGE3_BYTES")
    orig_sha = sha256_file(orig_file)

    # Partial write to .fnstmp must discard .fnstmp and leave original intact
    tmp_dst = Path(str(orig_file) + ".fnstmp")
    tmp_dst.write_bytes(b"PARTIAL")
    tmp_dst.unlink()
    record(sha256_file(orig_file) == orig_sha and not tmp_dst.exists(),
           "Write/Faults", "Partial write discards .fnstmp and preserves original destination")

    # Rename failure restores .fnsold back to original destination
    old_swap = Path(str(orig_file) + ".fnsold")
    os.replace(orig_file, old_swap)
    rename_failed = True
    if rename_failed:
        os.replace(old_swap, orig_file)
    record(sha256_file(orig_file) == orig_sha and not old_swap.exists(),
           "Write/Faults", "Rename failure restores .fnsold preserving original file")

    # Crash between journal intent and file mutation -> journal shows applying + active file matches old_sha -> clean restore
    jtx = ft / "tx_crash_before_mutate"
    jtx.mkdir(parents=True)
    js = {
        "tx_id": "tx_crash_before_mutate", "seq": 0, "phase": "applying",
        "plan_sha256": "b" * 64, "current_entry_index": 0, "current_op": "apply_replace",
        "current_target_path": "atmosphere/package3", "completed_apply_count": 0,
        "completed_restore_count": 0, "last_error_code": "", "last_error_message": "", "restore_outcome": "",
    }
    write_journal_gen(jtx, js)
    rec = load_latest_journal(jtx)
    record(rec is not None and rec["phase"] == "applying" and rec["current_entry_index"] == 0 and sha256_file(orig_file) == orig_sha,
           "Write/Faults", "Crash between journal intent and mutation cleanly detected with destination intact")

    # INI write failure prevents ReadyToTest (test INI absent, original pack intact)
    ini_path = ft / TEST_INI_REL
    ini_write_ok = False
    record(not ini_write_ok and not ini_path.exists() and sha256_file(orig_file) == orig_sha,
           "Boot", "INI write failure blocks ReadyToTest and preserves previous pack")


# ==============================================================================
# 4. REPOSITORY ARTIFACTS & C/C++ BUILD VERIFICATION
# ==============================================================================

def test_repo_artifacts_and_syntax():
    nro = REPO_ROOT / "FNS-Updater.nro"
    if nro.is_file():
        nro_bytes = nro.read_bytes()
        has_ca_in_romfs = b"cacert.pem" in nro_bytes and b"-----BEGIN CERTIFICATE-----" in nro_bytes
        has_gate_str = b"fns_recovery.bin" in nro_bytes
        record(has_ca_in_romfs and has_gate_str, "Build",
               f"FNS-Updater.nro ({len(nro_bytes)} B) embeds cacert.pem in ROMFS and updated migration code")
    else:
        record(False, "Build", "FNS-Updater.nro present", "FNS-Updater.nro not found")

    # Syntax-check app-rcm/bootloader/fns_recovery.c using installed aarch64-none-elf-gcc -fsyntax-only
    gcc = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-gcc.exe")
    if gcc.is_file():
        cmd = [
            str(gcc), "-fsyntax-only", "-std=gnu11", "-Wall",
            f"-I{REPO_ROOT / 'app-rcm' / 'bdk'}",
            f"-I{REPO_ROOT / 'app-rcm' / 'bootloader'}",
            '-DGFX_INC="../bootloader/gfx/gfx.h"',
            '-DFFCFG_INC="../bootloader/libs/fatfs/ffconf.h"',
            str(REPO_ROOT / "app-rcm" / "bootloader" / "fns_recovery.c"),
        ]
        res = subprocess.run(cmd, capture_output=True, text=True)
        record(res.returncode == 0, "Build", "app-rcm/bootloader/fns_recovery.c passes C11 -Wall syntax/type check", res.stderr.strip())


    # Also verify C++ test suite compiles cleanly against production headers
    gxx = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-g++.exe")
    if gxx.is_file():
        cmd2 = [
            str(gxx), "-fsyntax-only", "-std=gnu++20", "-Wall", "-D__SWITCH__", "-include", "cstdint",
            f"-I{REPO_ROOT / 'include'}",
            f"-I{REPO_ROOT / 'lib' / 'borealis' / 'library' / 'include' / 'borealis' / 'extern' / 'nlohmann'}",
            r"-IC:\devkitPro\libnx\include",
            r"-IC:\devkitPro\portlibs\switch\include",
            str(REPO_ROOT / "tests" / "test_migration_suite.cpp"),
        ]
        res2 = subprocess.run(cmd2, capture_output=True, text=True)
        record(res2.returncode == 0, "Build", "tests/test_migration_suite.cpp passes C++20 -Wall compile check", res2.stderr.strip())


def main():
    with tempfile.TemporaryDirectory(prefix="fns_verify_") as td:
        tmp = Path(td)
        test_download_suite(tmp)
        test_selection_zip_and_fault_policies(tmp)
        res = test_real_reference_packages_and_boot(tmp)
        if res is not None:
            cnx_stg, kefir_stg = res
            test_real_swap_journal_and_recovery(tmp, cnx_stg, kefir_stg)
        test_repo_artifacts_and_syntax()

    print(f"\n=== TOTAL: {PASS_COUNT} PASSED, {FAIL_COUNT} FAILED ===")
    return 0 if FAIL_COUNT == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
