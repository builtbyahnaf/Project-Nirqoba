"""Self-tests for tests/run_tests.py (stdlib unittest only).

Run from the repository root with:
    python -m unittest tests.test_run_tests -v
"""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import uuid
from pathlib import Path
from unittest import mock

RUNNER_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(RUNNER_DIR))

import run_tests


class RunnerSelfTests(unittest.TestCase):
    def test_malformed_expect_is_case_failure(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)
            (p / "expect.json").write_text("{", encoding="utf-8")
            ok, msg = run_tests.run_case(p, Path("missing.exe"), p)
            self.assertFalse(ok)
            self.assertIn("cannot read", msg)
            self.assertIn("expect.json", msg)

    def test_missing_expect_is_case_failure(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)
            (p / "main.nrqba").write_text("int function main() { return 0; }\n", encoding="utf-8")
            ok, msg = run_tests.run_case(p, Path("missing.exe"), p)
            self.assertFalse(ok)
            self.assertIn("missing expect.json", msg)

    def test_unknown_key_fails(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)
            (p / "expect.json").write_text('{"typo": 1}', encoding="utf-8")
            ok, msg = run_tests.run_case(p, Path("missing.exe"), p)
            self.assertFalse(ok)
            self.assertIn("typo", msg)

    def test_non_object_expect_fails(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)
            (p / "expect.json").write_text("[]", encoding="utf-8")
            ok, msg = run_tests.run_case(p, Path("missing.exe"), p)
            self.assertFalse(ok)
            self.assertIn("object", msg)

    def test_all_expected_keys_are_allowlisted(self):
        # Every key the repository's fixtures actually use must be accepted.
        keys = set()
        for rootname in ("integration", "memory_model"):
            root = run_tests.REPO_ROOT / "tests" / rootname
            if not root.exists():
                continue
            for path in root.rglob("expect.json"):
                keys.update(json.loads(path.read_text(encoding="utf-8")))
        missing = sorted(keys - run_tests.ALLOWED_EXPECT_KEYS)
        self.assertEqual(missing, [], f"fixture keys not in allowlist: {missing}")
        self.assertEqual(sorted(keys - run_tests.ALLOWED_EXPECT_KEYS), [])

    def test_discovery_finds_orphan_and_skips_nested(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            normal = root / "positive" / "normal"
            normal.mkdir(parents=True)
            (normal / "expect.json").write_text("{}", encoding="utf-8")
            (normal / "main.nrqba").write_text("", encoding="utf-8")
            (normal / "helper").mkdir()
            (normal / "helper" / "main.nrqba").write_text("", encoding="utf-8")
            nested = normal / "nested_case"
            nested.mkdir()
            (nested / "expect.json").write_text("{}", encoding="utf-8")
            (nested / "main.nrqba").write_text("", encoding="utf-8")
            orphan = root / "positive" / "orphan"
            orphan.mkdir(parents=True)
            (orphan / "main.nrqba").write_text("", encoding="utf-8")
            spec_only = root / "cli" / "raw"
            spec_only.mkdir(parents=True)
            (spec_only / "expect.json").write_text("{}", encoding="utf-8")
            cases = run_tests.discover_cases([(root, "")])
            names = [name for _, name in cases]
            self.assertEqual(
                names,
                [
                    "cli/raw",
                    "positive/normal",
                    "positive/normal/nested_case",
                    "positive/orphan",
                ],
            )

    def test_discovery_respects_prefix(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            case = root / "case"
            case.mkdir()
            (case / "main.nrqba").write_text("", encoding="utf-8")
            (case / "expect.json").write_text("{}", encoding="utf-8")
            cases = run_tests.discover_cases([(root, "memory_model/")])
            self.assertEqual(cases, [(case, "memory_model/case")])

    def test_error_code_is_required_in_stderr(self):
        ok, _ = run_tests.check_outputs({"expect_error_code": "NRQ3015"}, "", "", "check")
        self.assertFalse(ok)
        ok, _ = run_tests.check_outputs(
            {"expect_error_code": "NRQ3015"}, "", "error[NRQ3015]: bad", "check"
        )
        self.assertTrue(ok)

    def test_error_code_checked_by_run_case_with_spec(self):
        with tempfile.TemporaryDirectory() as d:
            case_dir = Path(d)
            (case_dir / "main.nrqba").write_text("", encoding="utf-8")
            spec = {"mode": "check", "expect_exit": 1, "expect_error_code": "NRQ3015"}
            with mock.patch.object(
                run_tests, "run_command", return_value=(1, "", "error[NRQ3015]: bad")
            ):
                ok, msg = run_tests.run_case_with_spec(case_dir, Path("fake.exe"), case_dir, spec)
            self.assertTrue(ok, msg)
            with mock.patch.object(
                run_tests, "run_command", return_value=(1, "", "error[NRQ9999]: other")
            ):
                ok, msg = run_tests.run_case_with_spec(case_dir, Path("fake.exe"), case_dir, spec)
            self.assertFalse(ok)
            self.assertIn("NRQ3015", msg)

    def test_crlf_comparison_normalizes(self):
        ok, _ = run_tests.check_outputs({"expect_stdout_contains": "a\nb"}, "a\r\nb", "", "run")
        self.assertTrue(ok)

    def test_run_command_normalizes_crlf_and_uses_repo_root(self):
        script = (
            "import os, sys; "
            "sys.stdout.buffer.write(b'a\\r\\nb\\n' + os.getcwd().encode()); "
            "sys.stderr.buffer.write(b'c\\r\\nd\\n')"
        )
        before = os.getcwd()
        with tempfile.TemporaryDirectory() as d:
            os.chdir(d)
            try:
                code, out, err = run_tests.run_command([sys.executable, "-c", script])
            finally:
                os.chdir(before)
        self.assertEqual(code, 0)
        self.assertEqual(err, "c\nd\n")
        lines = out.splitlines()
        self.assertEqual(lines[:2], ["a", "b"])
        self.assertEqual(Path(lines[2]).resolve(), run_tests.REPO_ROOT.resolve())

    def test_run_command_rejects_invalid_utf8_output(self):
        with self.assertRaises(UnicodeDecodeError):
            run_tests.run_command(
                [sys.executable, "-c", "import sys; sys.stdout.buffer.write(b'\\xff\\xfe')"]
            )

    def test_timeout_produces_case_timeout_error(self):
        with self.assertRaises(run_tests.CaseTimeoutError) as ctx:
            with run_tests.case_timeout(0.5):
                run_tests.run_command(
                    [sys.executable, "-c", "import time; time.sleep(10)"]
                )
        self.assertIn("timed out", str(ctx.exception))

    def test_zero_match_filter_fails(self):
        before = os.getcwd()
        with tempfile.TemporaryDirectory() as d:
            os.chdir(d)
            try:
                result = subprocess.run(
                    [
                        sys.executable,
                        str(RUNNER_DIR / "run_tests.py"),
                        "--compiler",
                        sys.executable,
                        "--filter",
                        "definitely_no_such_case_xyz",
                    ],
                    cwd=d,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE,
                    text=True,
                    encoding="utf-8",
                )
            finally:
                os.chdir(before)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("matched zero", result.stdout)

    def test_per_case_failures_do_not_abort_run(self):
        tag = f"runner_selftest_{os.getpid()}_{uuid.uuid4().hex[:8]}"
        root = run_tests.REPO_ROOT / "tests" / "integration" / "positive"
        malformed = root / f"{tag}_malformed"
        orphan = root / f"{tag}_orphan"
        malformed.mkdir(parents=True)
        orphan.mkdir(parents=True)
        try:
            (malformed / "expect.json").write_text("{ not json", encoding="utf-8")
            (orphan / "main.nrqba").write_text(
                "int function main() { return 0; }\n", encoding="utf-8"
            )
            result = subprocess.run(
                [
                    sys.executable,
                    str(RUNNER_DIR / "run_tests.py"),
                    "--compiler",
                    sys.executable,
                    "--skip-memory-model",
                    "--filter",
                    tag,
                ],
                cwd=str(run_tests.REPO_ROOT),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(f"Total: 2 | Passed: 0 | Failed: 2", result.stdout)
            self.assertNotIn("Traceback", result.stdout + result.stderr)
            self.assertIn("missing expect.json", result.stdout)
        finally:
            run_tests.remove_tree(malformed)
            run_tests.remove_tree(orphan)


if __name__ == "__main__":
    unittest.main()
