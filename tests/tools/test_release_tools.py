"""Tests of the release tools in tools/ against a local HTTP server and a fake gh.

Run: python3 -m unittest discover -s tests/tools -p "test_*.py"
"""

import hashlib
import http.server
import importlib.util
import json
import os
import pathlib
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import unittest

TOOLS = pathlib.Path(__file__).resolve().parents[2] / "tools"
TOKEN = "secret-job-token"
COMMIT = "0123456789abcdef0123456789abcdef01234567"


def load_tool(name):
    spec = importlib.util.spec_from_file_location(name, TOOLS / f"{name}.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


collect_dlls = load_tool("collect_dlls")
publisher = load_tool("publish_gitlab_release")


class FakeGitLab(http.server.ThreadingHTTPServer):
    """Generic package registry and releases of one project, in memory."""

    def __init__(self):
        super().__init__(("127.0.0.1", 0), FakeGitLabHandler)
        self.packages = {}
        self.releases = {}
        self.corrupt = False
        self.api = f"http://127.0.0.1:{self.server_port}/api/v4"
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def close(self):
        self.shutdown()
        self.server_close()


class FakeGitLabHandler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, body=b""):
        self.send_response(code)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        return self.rfile.read(int(self.headers["Content-Length"]))

    def do_GET(self):
        name = self.path.rsplit("/", 1)[-1]
        if "/releases/" in self.path:
            release = self.server.releases.get(name)
            self.reply(200 if release else 404, json.dumps(release).encode() if release else b"")
        elif self.path in self.server.packages:
            data = self.server.packages[self.path]
            self.reply(200, data + b"x" if self.server.corrupt else data)
        else:
            self.reply(404)

    def do_PUT(self):
        data = self.body()
        if self.headers["JOB-TOKEN"] != TOKEN:
            self.reply(401)
            return
        self.server.packages[self.path] = data
        self.reply(201)

    def do_POST(self):
        payload = json.loads(self.body())
        if self.headers["JOB-TOKEN"] != TOKEN:
            self.reply(401)
            return
        payload["commit"] = {"id": COMMIT}
        self.server.releases[payload["tag_name"]] = payload
        self.reply(201)


class ReleaseTestCase(unittest.TestCase):
    def setUp(self):
        self.gitlab = FakeGitLab()
        self.addCleanup(self.gitlab.close)
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.dir = pathlib.Path(temp.name)
        self.files = []
        for name in ("PolySeg-1.0.0-x86_64.AppImage", "PolySeg-1.0.0-win64.zip"):
            self.add_asset(name, name.encode() * 100)

    def add_asset(self, name, data):
        path = self.dir / name
        path.write_bytes(data)
        checksum = self.dir / (name + ".sha256")
        checksum.write_text(f"{hashlib.sha256(data).hexdigest()}  {name}\n")
        self.files += [path, checksum]

    def publish(self, tag="v1.0.0"):
        client = publisher.GitLab(self.gitlab.api, "42", TOKEN)
        publisher.publish(client, tag, "The notes", publisher.read_assets(self.files))


class PublishGitLabReleaseTest(ReleaseTestCase):
    def test_uploads_files_and_creates_the_release(self):
        self.publish()
        release = self.gitlab.releases["v1.0.0"]
        self.assertEqual(release["description"], "The notes")
        links = {link["name"]: link for link in release["assets"]["links"]}
        self.assertEqual(sorted(links), sorted(path.name for path in self.files))
        link = links["PolySeg-1.0.0-win64.zip"]
        self.assertEqual(link["direct_asset_path"], "/PolySeg-1.0.0-win64.zip")
        self.assertTrue(
            link["url"].endswith("/packages/generic/polyseg/1.0.0/PolySeg-1.0.0-win64.zip"))

    def test_an_existing_release_is_not_changed(self):
        self.publish()
        self.gitlab.packages.clear()
        with self.assertRaisesRegex(publisher.ReleaseError, "already exists"):
            self.publish()
        self.assertEqual(self.gitlab.packages, {})

    def test_corrupted_upload_creates_no_release(self):
        self.gitlab.corrupt = True
        with self.assertRaisesRegex(publisher.ReleaseError, "different content"):
            self.publish()
        self.assertEqual(self.gitlab.releases, {})

    def test_wrong_or_missing_checksum_is_refused(self):
        self.files[0].write_bytes(b"changed")
        with self.assertRaisesRegex(publisher.ReleaseError, "does not match"):
            publisher.read_assets(self.files)
        with self.assertRaisesRegex(publisher.ReleaseError, "is missing"):
            publisher.read_assets(self.files[2:3])

    def test_command_line_in_the_job_environment(self):
        env = dict(os.environ, CI_API_V4_URL=self.gitlab.api, CI_PROJECT_ID="42",
                   CI_JOB_TOKEN=TOKEN)
        result = subprocess.run(
            [sys.executable, "-I", TOOLS / "publish_gitlab_release.py", "v1.0.0", *self.files],
            env=env, capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn(TOKEN, result.stdout + result.stderr)
        self.assertIn("v1.0.0", self.gitlab.releases)

    def test_changelog_section(self):
        text = "# Changelog\n\n## 1.1.0\n\nNew\n\n## [1.0.0] - 2027-01-01\n\nFirst\n### Sub\n"
        self.assertEqual(publisher.changelog_section(text, "1.1.0"), "New")
        self.assertEqual(publisher.changelog_section(text, "1.0.0"), "First\n### Sub")
        for version in ("1.0", "2.0.0"):
            with self.assertRaises(publisher.ReleaseError):
                publisher.changelog_section(text, version)

    def test_tag_must_be_a_version(self):
        for tag in ("1.0.0", "v1.0", "v1.0.0/../x", "v1.0.0-rc1"):
            with self.assertRaises(publisher.ReleaseError):
                publisher.version_of(tag)


class PublishGitHubReleaseTest(ReleaseTestCase):
    def setUp(self):
        super().setUp()
        self.publish()
        self.log = self.dir / "gh.log"
        bin_dir = self.dir / "bin"
        bin_dir.mkdir()
        gh = bin_dir / "gh"
        # Answers the queries of the script from the environment, logs "release create".
        gh.write_text("""#!/bin/bash
case "$1 $2" in
  "api repos/lstachowicz/PolySeg") echo "$FAKE_ARCHIVED" ;;
  "api repos/lstachowicz/PolySeg/commits/v1.0.0") [ -n "$FAKE_COMMIT" ] && echo "$FAKE_COMMIT" ;;
  "release view") [ -n "$FAKE_RELEASE" ] ;;
  "release create") printf '%s\\n' "$@" >> "$FAKE_LOG" ;;
  *) echo "unexpected: $*" >&2; exit 9 ;;
esac
""")
        gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
        self.env = dict(os.environ, PATH=f"{bin_dir}{os.pathsep}{os.environ['PATH']}",
                        POLYSEG_GITLAB_API=self.gitlab.api, FAKE_ARCHIVED="false",
                        FAKE_COMMIT=COMMIT, FAKE_RELEASE="", FAKE_LOG=str(self.log))

    def run_script(self, *args, **env):
        return subprocess.run(["bash", TOOLS / "publish_github_release.sh", *args],
                              env={**self.env, **env}, capture_output=True, text=True, check=False)

    def test_creates_the_release_with_all_files(self):
        result = self.run_script("v1.0.0")
        self.assertEqual(result.returncode, 0, result.stderr)
        arguments = self.log.read_text().splitlines()
        self.assertIn("--verify-tag", arguments)
        for path in self.files:
            self.assertIn(path.name, arguments)

    def test_dry_run_changes_nothing(self):
        result = self.run_script("--dry-run", "v1.0.0")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("would create release v1.0.0", result.stdout)
        self.assertFalse(self.log.exists())

    def test_github_problems_stop_the_upload(self):
        for env, message in (({"FAKE_ARCHIVED": "true"}, "archived"),
                             ({"FAKE_COMMIT": ""}, "does not exist"),
                             ({"FAKE_COMMIT": "f" * 40}, "is commit"),
                             ({"FAKE_RELEASE": "1"}, "already exists")):
            result = self.run_script("v1.0.0", **env)
            self.assertEqual(result.returncode, 1)
            self.assertIn(message, result.stderr)
        self.assertFalse(self.log.exists())

    def test_corrupted_download_stops_the_upload(self):
        self.gitlab.corrupt = True
        self.assertNotEqual(self.run_script("v1.0.0").returncode, 0)
        self.assertFalse(self.log.exists())

    def test_unsafe_names_and_addresses_are_refused(self):
        links = self.gitlab.releases["v1.0.0"]["assets"]["links"]
        original = dict(links[0])
        for change in ({"name": "../evil"}, {"name": "-R"}, {"url": "https://example.org/x"}):
            links[0] = {**original, **change}
            result = self.run_script("v1.0.0")
            self.assertEqual(result.returncode, 1)
            self.assertIn("unexpected", result.stderr)
        self.assertFalse(self.log.exists())

    def test_usage(self):
        for args in ((), ("1.0.0",), ("v1.0.0", "x"), ("--force", "v1.0.0")):
            self.assertEqual(self.run_script(*args).returncode, 2)


class CollectDllsTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = pathlib.Path(temp.name)
        self.app, self.first, self.second = root / "app", root / "first", root / "second"
        for directory in (self.app / "platforms", self.first, self.second):
            directory.mkdir(parents=True)
        (self.app / "App.exe").write_text("exe")
        (self.app / "platforms/qwindows.dll").write_text("plugin")
        self.imports = {"App.exe": ["KERNEL32.dll", "Core.DLL"], "qwindows.dll": ["Gui.dll"],
                        "core.dll": ["runtime.dll"], "Gui.dll": ["core.dll"], "runtime.dll": []}

    def collect(self, sources):
        return collect_dlls.collect(self.app, sources, lambda path: self.imports[path.name])

    def test_copies_the_closure_and_prefers_the_first_source(self):
        (self.first / "runtime.dll").write_text("first")
        for name in ("core.dll", "Gui.dll", "runtime.dll"):
            (self.second / name).write_text("second")
        copied, missing = self.collect([self.first, self.second])
        self.assertEqual(sorted(copied), ["Gui.dll", "core.dll", "runtime.dll"])
        self.assertEqual(missing, [])
        self.assertEqual((self.app / "runtime.dll").read_text(), "first")
        self.assertEqual(self.collect([]), ([], []))

    def test_reports_missing_dlls_of_plugins(self):
        (self.first / "core.dll").write_text("")
        _, missing = self.collect([self.first])
        self.assertEqual(sorted(missing),
                         [("core.dll", "runtime.dll"), ("platforms/qwindows.dll", "Gui.dll")])

    def test_system_dlls(self):
        for name in ("KERNEL32.dll", "msvcrt.dll", "WINSPOOL.DRV",
                     "api-ms-win-core-synch-l1-2-0.dll"):
            self.assertTrue(collect_dlls.is_system_dll(name), name)
        for name in ("libstdc++-6.dll", "vcruntime140.dll", "Qt6Core.dll"):
            self.assertFalse(collect_dlls.is_system_dll(name), name)

    def test_parses_objdump_output(self):
        output = "\tDLL Name: Qt6Core.dll\n\tvma: x\n\n\tDLL Name: KERNEL32.dll\n"
        self.assertEqual(collect_dlls.parse_imports(output), ["Qt6Core.dll", "KERNEL32.dll"])


if __name__ == "__main__":
    for program in ("bash", "curl", "sha256sum"):
        assert shutil.which(program), f"{program} is needed"
    unittest.main()
