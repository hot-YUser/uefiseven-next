"""Automated verification of Stage 2 WinPE assets (ASCII purity, SetupAPI/cscript selftest)."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from uefiseven_iso.cli import ASSETS_DIR, is_wsl, normalize_crlf_ascii, to_win_path


class TestStage2Assets(unittest.TestCase):
    def test_stage2_assets_pure_7bit_ascii(self):
        for fn in ("winpeshl.ini", "UefiSevenSetup.vbs", "UefiSeven.unattended.ini"):
            raw = (ASSETS_DIR / fn).read_bytes()
            norm = normalize_crlf_ascii(raw, fn)
            self.assertGreater(len(norm), 20)
            self.assertNotIn(b"\n\n\r", norm)

    def test_winpeshl_ini_has_comma_syntax(self):
        txt = (ASSETS_DIR / "winpeshl.ini").read_text(encoding="ascii")
        self.assertIn("[LaunchApps]", txt)
        self.assertIn("wscript.exe,", txt)
        self.assertIn("UefiSevenSetup.vbs", txt)

    def test_vbs_selftest_via_cscript_when_available(self):
        cscript = shutil.which("cscript.exe") or shutil.which("cscript")
        if not cscript:
            self.skipTest("cscript.exe not available on this platform")

        vbs_bytes = normalize_crlf_ascii(
            (ASSETS_DIR / "UefiSevenSetup.vbs").read_bytes(), "UefiSevenSetup.vbs"
        )
        # Write temp script on Windows-accessible path when under WSL2
        if is_wsl():
            base = Path("/mnt/c/Windows/Temp")
            if not base.is_dir():
                self.skipTest("Windows temp dir not accessible")
            td = Path(tempfile.mkdtemp(prefix="u7_ut_", dir=str(base)))
        else:
            td = Path(tempfile.mkdtemp(prefix="u7_ut_"))
        try:
            script = td / "UefiSevenSetup.vbs"
            script.write_bytes(vbs_bytes)
            proc = subprocess.run(
                [cscript, "//NoLogo", to_win_path(script), "--selftest"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                check=False,
            )
            out = proc.stdout.decode("utf-8", "replace")
            self.assertEqual(proc.returncode, 0, f"cscript selftest failed:\n{out}")
            self.assertIn("SELFTEST_PASS", out)
        finally:
            shutil.rmtree(td, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
