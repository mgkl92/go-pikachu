import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "check_pr_size.py"
sys.path.insert(0, str(SCRIPT.parent))
import check_pr_size  # noqa: E402


class CheckPrSizeTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.repo = Path(self._tmp.name)
        self._git("init", "-q")
        self._git("config", "user.email", "test@example.com")
        self._git("config", "user.name", "Test")
        self._git("commit", "--allow-empty", "-qm", "base")

    def tearDown(self):
        self._tmp.cleanup()

    def _git(self, *args):
        subprocess.run(
            ["git", *args], cwd=self.repo, check=True, capture_output=True
        )

    def _write(self, relative, text):
        path = self.repo / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def _commit(self, message):
        self._git("add", "-A")
        self._git("commit", "-qm", message)

    def _check(self):
        return subprocess.run(
            [
                sys.executable, str(SCRIPT), "--base", "HEAD~1", "--head",
                "HEAD",
            ],
            cwd=self.repo,
            capture_output=True,
            text=True,
        )

    def test_rejects_650_line_production_diff(self):
        self._write("server/src/too_big.cc", "int value = 1;\n" * 650)
        self._commit("production")
        result = self._check()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("650", result.stderr)
        self.assertIn("hint: split", result.stderr)

    def test_allows_650_line_test_diff(self):
        self._write("server/tests/unit/big_test.cc", "void Test() {}\n" * 650)
        self._write(
            "client/features/bag/big.test.ts", "it('x', () => {});\n" * 650
        )
        self._commit("tests")
        result = self._check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("test lines", result.stdout)
        self.assertIn("note:", result.stderr)

    def test_allows_650_line_generated_and_lock_diff(self):
        self._write("server/src/tables/generated/big.cc", "int row;\n" * 650)
        self._write("server/src/protocol/cmd_generated.h", "int cmd;\n" * 650)
        self._write("client/pnpm-lock.yaml", "lock: true\n" * 650)
        self._write("client/package-lock.json", "{}\n" * 650)
        self._commit("generated")
        result = self._check()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_ignores_650_line_docs_diff(self):
        self._write("docs/notes.md", "note\n" * 650)
        self._commit("docs")
        result = self._check()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_parse_numstat_z_handles_renames_and_binary(self):
        output = b"5\t2\t\0old/path.cc\0new/path.cc\0-\t-\tassets/x.png\0"
        self.assertEqual(
            check_pr_size.parse_numstat_z(output),
            [
                check_pr_size.DiffEntry("new/path.cc", 5, 2),
                check_pr_size.DiffEntry("assets/x.png", 0, 0),
            ],
        )

if __name__ == "__main__":
    unittest.main()
