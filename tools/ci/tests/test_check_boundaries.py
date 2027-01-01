from __future__ import annotations

import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "check_boundaries.py"
FIXTURES = Path(__file__).resolve().parent / "fixtures" / "boundaries"
sys.path.insert(0, str(SCRIPT.parent))
import check_boundaries  # noqa: E402

LINE_RE = re.compile(r"^([^:]+):(\d+): ([a-z-]+): (.+)$")

EXPECTED_VIOLATIONS = [
    ("client/features/bag/net.ts", 2, "ts-cross-feature-import"),
    ("client/features/bag/net.ts", 4, "ts-cross-feature-import"),
    ("client/features/bag/net.ts", 6, "ts-cross-feature-import"),
    ("client/features/shop/index.ts", 3, "ts-cross-feature-import"),
    ("client/packages/core/src/model.ts", 1, "ts-pure-package-import-cc"),
    ("client/packages/wire/src/env.ts", 1, "ts-pure-package-import-cc"),
    ("server/src/modules/bag/model.h", 5, "cpp-cross-module-include"),
    ("server/src/modules/bag/model.h", 6, "cpp-cross-module-include"),
    ("server/src/modules/shop/service.h", 4, "cpp-cross-module-include"),
    ("server/src/net/session.cc", 2, "cpp-cross-module-include"),
]


class CheckBoundariesTest(unittest.TestCase):
    def _run(
        self, root: Path | None = None
    ) -> subprocess.CompletedProcess[str]:
        command = [sys.executable, str(SCRIPT)]
        if root is not None:
            command += ["--root", str(root)]
        return subprocess.run(
            command, capture_output=True, text=True, check=False
        )

    def _parse(
        self, stderr: str
    ) -> tuple[list[tuple[str, int, str]], list[str]]:
        parsed: list[tuple[str, int, str]] = []
        summary: list[str] = []
        for line in stderr.splitlines():
            match = LINE_RE.match(line)
            if match:
                parsed.append(
                    (match.group(1), int(match.group(2)), match.group(3))
                )
            else:
                summary.append(line)
        return parsed, summary

    def test_deliberate_violation_fixture_reports_all_file_and_line_numbers(
        self,
    ) -> None:
        result = self._run(FIXTURES / "violations")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        parsed, summary = self._parse(result.stderr)
        self.assertEqual(parsed, EXPECTED_VIOLATIONS)
        self.assertEqual(
            summary,
            ["boundary check failed: 10 violation(s) in 5 C++ files "
             "and 8 client files"],
        )
        for line in result.stderr.splitlines():
            if line.startswith("boundary check failed:"):
                continue
            self.assertRegex(line, LINE_RE)

    def test_clean_fixture_has_zero_false_positives(self) -> None:
        result = self._run(FIXTURES / "clean")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")
        self.assertEqual(
            result.stdout,
            "boundary check ok: 0 violation(s) in 8 C++ files "
            "and 8 client files\n",
        )

    def test_current_worktree_has_zero_false_positives(self) -> None:
        result = self._run()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")
        match = re.search(
            r"boundary check ok: 0 violation\(s\) in (\d+) C\+\+ files "
            r"and (\d+) client files",
            result.stdout,
        )
        self.assertIsNotNone(match, result.stdout)
        self.assertGreater(int(match.group(1)), 0)

    def test_missing_client_and_server_dirs_do_not_crash(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            result = self._run(tmp)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout,
            "boundary check ok: 0 violation(s) in 0 C++ files "
            "and 0 client files\n",
        )

    def test_nonexistent_root_exits_with_usage_error(self) -> None:
        missing = FIXTURES / "does-not-exist"
        result = self._run(missing)
        self.assertEqual(result.returncode, 2)
        self.assertIn("does not exist", result.stderr)

    def test_output_is_deterministic_and_sorted(self) -> None:
        first = self._run(FIXTURES / "violations")
        second = self._run(FIXTURES / "violations")
        self.assertEqual(first.stderr, second.stderr)
        parsed, _ = self._parse(first.stderr)
        self.assertEqual(parsed, sorted(parsed))

    def test_extracts_multiline_side_effect_and_dynamic_imports(
        self,
    ) -> None:
        lines = check_boundaries.strip_comments(
            "import {\n  a,\n} from '../shop/private';\n"
            "import 'cc';\n"
            "const x = await import(\"../shop/state\");\n"
            "// import { b } from 'cc';\n"
        )
        self.assertEqual(
            list(check_boundaries.iter_ts_imports(lines)),
            [(1, "../shop/private"), (4, "cc"), (5, "../shop/state")],
        )

    def test_strip_comments_preserves_strings_and_line_numbers(self) -> None:
        lines = check_boundaries.strip_comments(
            "const url = 'http://x'; // tail\n"
            "/* block\n"
            "import 'cc';\n"
            "*/\n"
            "import 'cc';\n"
        )
        self.assertEqual(lines[0], (1, "const url = 'http://x'; "))
        self.assertEqual(lines[1], (2, ""))
        self.assertEqual(lines[2], (3, ""))
        self.assertEqual(lines[3], (4, ""))
        self.assertEqual(lines[4], (5, "import 'cc';"))

    def test_strip_comments_masks_raw_strings_and_templates(self) -> None:
        raw_lines = check_boundaries.strip_comments(
            'const char* raw = R"(\n'
            '#include "shop/service.h"\n'
            ')";\n'
            '#include "shop/service.h"\n'
        )
        includes = [line for _, line in raw_lines if "#include" in line]
        self.assertEqual(includes, ['#include "shop/service.h"'])

        template_lines = check_boundaries.strip_comments(
            "const s = `\n"
            "import 'cc';\n"
            "`;\n"
            "import 'cc';\n"
        )
        self.assertEqual(
            list(check_boundaries.iter_ts_imports(template_lines)),
            [(4, "cc")],
        )

    def test_alias_and_modules_root_relative_resolution(self) -> None:
        self.assertEqual(
            check_boundaries.resolve_feature_spec(
                "client/features/bag/net.ts",
                "@pkqgo/features/shop/state",
            ),
            ("shop", "state"),
        )
        violations = check_boundaries.check_cpp_file(
            "server/src/modules/bag/clean.cc",
            [(1, '#include "shop/service.h"')],
            {"bag", "shop"},
        )
        self.assertEqual(len(violations), 1)
        self.assertEqual(violations[0].rule, "cpp-cross-module-include")

    def test_script_stays_within_line_budget(self) -> None:
        source = SCRIPT.read_text(encoding="utf-8")
        self.assertLessEqual(len(source.splitlines()), 250)


if __name__ == "__main__":
    unittest.main()
