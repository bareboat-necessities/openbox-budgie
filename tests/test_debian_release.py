"""Exercise the release contract and publisher against actual .deb fixtures."""

import argparse
from contextlib import redirect_stdout, redirect_stderr
import hashlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit
from urllib.request import Request

import debian_release as release


class FakeGitHub:
    def __init__(self):
        self.release = None
        self.uploaded = {}
        self.contents = {}
        self.events = []
        self.interrupt_upload = None
        self.interrupt_publish = False
        self.starter_upload = None
        self.reject_upload = False
        self.api_digest = False

    def verify_tag(self, tag, commit):
        self.events.append(("verify-tag", tag, commit))

    def find_release(self, tag):
        return None if self.release is None else self.release.copy()

    def create_draft(self, manifest, title, notes):
        self.events.append(("create-draft",))
        self.release = {"id": 7, "draft": True, "prerelease": False}
        return self.release.copy()

    def assets(self, release_id):
        return list(self.uploaded.values())

    def upload(self, release_id, name, path):
        self.events.append(("upload", name))
        if self.reject_upload:
            raise release.GitHubError("missing write permission", status=404)
        asset_id = len(self.contents) + 100
        actual_name = name.replace("+", ".")
        if actual_name in self.uploaded:
            raise release.GitHubError("asset exists", status=422)
        interrupted_starter = self.starter_upload == name
        contents = path.read_bytes() if not interrupted_starter else b""
        asset = {"id": asset_id, "name": actual_name, "label": release.LABEL_PREFIX + name,
                 "size": len(contents), "state": "starter" if interrupted_starter else "uploaded"}
        if self.api_digest:
            asset["digest"] = "sha256:" + hashlib.sha256(contents).hexdigest()
        self.uploaded[actual_name] = asset
        self.contents[asset_id] = contents
        if interrupted_starter:
            self.starter_upload = None
            raise release.GitHubError("server bad gateway", status=502, retry_delay=1)
        if self.interrupt_upload == name:
            self.interrupt_upload = None
            raise release.GitHubError("upload response lost", retry_delay=1)
        return asset

    def digest(self, asset_id, expected_size):
        self.events.append(("digest", asset_id))
        return hashlib.sha256(self.contents[asset_id]).hexdigest()

    def delete_starter(self, asset_id):
        item = next(item for item in self.uploaded.values() if item["id"] == asset_id)
        self.assert_starter(item)
        self.events.append(("delete-starter", item["name"]))
        del self.uploaded[item["name"]]

    @staticmethod
    def assert_starter(item):
        if item["state"] != "starter" or item["size"] != 0:
            raise AssertionError("Publisher attempted to delete a complete asset")

    def publish_draft(self, release_id):
        self.events.append(("publish-draft",))
        if not {release.MANIFEST, release.CHECKSUMS} <= self.uploaded.keys():
            raise AssertionError("Publisher tried to publish an incomplete release")
        self.release["draft"] = False
        if self.interrupt_publish:
            self.interrupt_publish = False
            raise release.GitHubError("draft publish response lost", retry_delay=1)
        return self.release.copy()


class PublisherTests(unittest.TestCase):
    def setUp(self):
        quiet = self.enterContext(redirect_stdout(io.StringIO()))
        self.enterContext(redirect_stderr(quiet))
        self.enterContext(patch.object(release.time, "sleep"))
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.staged = self.root / "staged"
        self.inputs = self.root / "inputs"
        self.notes = self.root / "notes.txt"
        self.notes.write_text("Release under test.\n")
        self.flags = argparse.Namespace(
            repository="bareboat-necessities/example",
            tag="v1.0.0",
            source_commit="1" * 40,
            suite_dir=[f"{suite}={self.inputs / suite}" for suite in release.SUITES],
            output=self.staged,
            asset=[],
            require_package=["example", "example-session"],
        )
        self.publish_args = argparse.Namespace(directory=self.staged, notes_file=self.notes,
                                               title="Example", require_package=self.flags.require_package)
        self.marker = {"schema_version": 1, "url": "https://github.com/bareboat-necessities/example",
                       "release_tag": self.flags.tag, "name": "Example",
                       "description": "Example package suite."}
        for suite, deb_number in (("bookworm", 12), ("trixie", 13)):
            version = f"1.0.0-1+deb{deb_number}u1+202612021936"
            for arch in ("amd64", "arm64", "armhf"):
                self.build(suite, "example", arch, version)
            self.build(suite, "example-session", "all", version)
            self.build(suite, "example-dbgsym", "amd64", version)

    def build(self, suite, package, arch, version):
        root = self.root / "build"
        control = root / "DEBIAN" / "control"
        control.parent.mkdir(parents=True, exist_ok=True)
        control.write_text(f"Package: {package}\nVersion: {version}\nArchitecture: {arch}\n"
                           "Maintainer: Fixture <fixture@example.com>\nDescription: Test fixture\n")
        directory = self.inputs / suite
        directory.mkdir(parents=True, exist_ok=True)
        path = directory / f"{package}_misleading_{suite}+{arch}.deb"
        subprocess.run(["dpkg-deb", "--build", "--root-owner-group", str(root), str(path)],
                       check=True, stdout=subprocess.DEVNULL)

    def test_staging_uses_internal_metadata_and_keeps_debug_support(self):
        release.stage(self.flags, self.marker)
        manifest, files, _ = release.verify(self.staged, marker=self.marker)
        self.assertEqual(len(manifest["packages"]), 8)
        self.assertEqual(sum("-dbgsym" in name for name in files), 2)
        self.assertEqual({item["architecture"] for item in manifest["packages"]},
                         {"all", "armhf", "arm64", "amd64"})
        self.assertTrue(all(item["version"].startswith("1.0.0-1+deb")
                            and "misleading" in item["asset"] for item in manifest["packages"]))
        schema = Path(__file__).resolve().parents[1] / "scripts" / "debian-packages.schema.json"
        if schema.is_file():
            try:
                import jsonschema
            except ModuleNotFoundError:
                return
            jsonschema.Draft202012Validator(json.loads(schema.read_text())).validate(manifest)

    def test_checked_in_marker_identifies_the_project_and_release_tag(self):
        root = Path(__file__).resolve().parents[1]
        path = root / "embarcos-pkg.json"
        marker = release.load_marker(path)
        tag = subprocess.check_output(["scripts/ci.sh", "release-tag"], cwd=root, text=True).strip()
        release.validate_marker_reference(marker, "bareboat-necessities/openbox-budgie", tag)

    def test_invalid_marker_is_rejected(self):
        path = self.root / "embarcos-pkg.json"
        for field, value in (("schema", 1), ("url", "https://example.com/invalid"),
                             ("release_tag", "not a Git tag"), ("name", True), ("description", " ")):
            with self.subTest(field=field):
                path.write_text(json.dumps({**self.marker, field: value}))
                with self.assertRaises(release.ReleaseError):
                    release.load_marker(path)

    def test_marker_schema_version_must_be_the_integer_one(self):
        path = self.root / "embarcos-pkg.json"
        for version in (True, 1.0, "1", 2):
            with self.subTest(version=version):
                path.write_text(json.dumps({**self.marker, "schema_version": version}))
                with self.assertRaisesRegex(release.ReleaseError, "schema_version must be the integer 1"):
                    release.load_marker(path)
        path.write_text(json.dumps({key: value for key, value in self.marker.items() if key != "schema_version"}))
        with self.assertRaisesRegex(release.ReleaseError, "invalid package marker fields"):
            release.load_marker(path)

    def test_manifest_must_match_marker_before_publish(self):
        release.stage(self.flags, self.marker)
        api = FakeGitHub()
        other_tag = {**self.marker, "release_tag": "v9.9.9"}
        with self.assertRaisesRegex(release.ReleaseError, "Release tag differs from the package marker"):
            release.publish(self.publish_args, api, other_tag)
        self.assertEqual(api.events, [])
        other_repo = {**self.marker, "url": "https://github.com/example/wrong-repo"}
        with self.assertRaisesRegex(release.ReleaseError, "Repository URL differs from the package marker"):
            release.verify(self.staged, marker=other_repo)

    def test_full_git_object_ids(self):
        for length in (40, 64):
            release.validate_coordinates(self.marker["url"], "v1.0.0", "a" * length)
        for length in (39, 41, 63, 65):
            with self.assertRaisesRegex(release.ReleaseError, "Expected full source commit SHA"):
                release.validate_coordinates(self.marker["url"], "v1.0.0", "a" * length)

    def test_reject_missing_target(self):
        for path in (self.inputs / "trixie").glob("*armhf.deb"):
            path.unlink()
        with self.assertRaisesRegex(release.ReleaseError, "Incomplete target coverage"):
            release.stage(self.flags)
        self.assertFalse(self.staged.exists())

    def test_reject_malformed_and_untrusted_entries(self):
        release.stage(self.flags)
        manifest, _, _ = release.verify(self.staged)
        for key, bad_value in (("asset", "../path.deb"), ("suite", []),
                               ("version", "-e"), ("architecture", {}), ("size", True)):
            with self.subTest(key=key):
                entry = manifest["packages"][0]
                previous, entry[key] = entry[key], bad_value
                with self.assertRaises(release.ReleaseError):
                    release.validate_manifest(manifest)
                entry[key] = previous

    def test_stage_rejects_tampering_even_with_updated_checksums(self):
        release.stage(self.flags)
        manifest, files, _ = release.verify(self.staged)
        entry = next(item for item in manifest["packages"] if item["package"] == "example")
        old_version = entry["version"]
        entry["version"] = "9.9.9"
        with self.assertRaisesRegex(release.ReleaseError, "builds disagree"):
            release.validate_manifest(manifest)
        entry["sha256"] = "0" * 64
        entry["version"] = old_version
        files[release.MANIFEST].write_bytes(release.manifest_bytes(manifest))
        files[release.CHECKSUMS].write_bytes(release.checksum_bytes(
            {name: release.file_sha256(path) for name, path in files.items() if name != release.CHECKSUMS}))
        with self.assertRaisesRegex(release.ReleaseError, "binary metadata differs"):
            release.verify(self.staged)

    def test_publish_uses_actual_github_names_and_reruns_without_writes(self):
        release.stage(self.flags)
        api = FakeGitHub()
        release.publish(self.publish_args, api)
        uploaded_manifest = json.loads(api.contents[api.uploaded[release.MANIFEST]["id"]])
        uploaded_packages = uploaded_manifest["packages"]
        self.assertEqual({item["asset"] for item in uploaded_packages},
                         {name for name in api.uploaded if "-dbgsym" not in name and name.endswith(".deb")})
        self.assertTrue(all("+" not in item["asset"] and "+" in item["version"] for item in uploaded_packages))
        self.assertTrue(all(item["version"].endswith("+202612021936") for item in uploaded_packages))
        checksums = api.contents[api.uploaded[release.CHECKSUMS]["id"]].decode()
        self.assertEqual({line.split("  ", 1)[1] for line in checksums.splitlines()},
                         api.uploaded.keys() - {release.CHECKSUMS})
        self.assertEqual(api.events[-1], ("publish-draft",))
        self.assertLess(api.events.index(("upload", release.CHECKSUMS)),
                        api.events.index(("upload", release.MANIFEST)))
        api.events.clear()
        release.publish(self.publish_args, api)
        self.assertFalse([event for event in api.events if event[0] not in {"verify-tag", "digest"}])

    def test_resume_partial_upload_and_lost_publish_response(self):
        release.stage(self.flags)
        api = FakeGitHub()
        api.api_digest = True
        api.interrupt_upload = "example_misleading_bookworm+armhf.deb"
        api.starter_upload = "example_misleading_trixie+armhf.deb"
        api.interrupt_publish = True
        release.publish(self.publish_args, api)
        self.assertFalse(api.release["draft"])
        self.assertEqual(api.events.count(("upload", "example_misleading_bookworm+armhf.deb")), 1)
        self.assertEqual(api.events.count(("upload", "example_misleading_trixie+armhf.deb")), 2)
        self.assertEqual(api.events.count(("delete-starter", "example_misleading_trixie.armhf.deb")), 1)
        self.assertFalse([event for event in api.events if event[0] == "digest"])

    def test_conflicting_existing_bytes_never_replaced(self):
        release.stage(self.flags)
        api = FakeGitHub()
        release.publish(self.publish_args, api)
        asset = api.uploaded["example_misleading_bookworm.amd64.deb"]
        api.contents[asset["id"]] = b"x" * asset["size"]
        api.events.clear()
        with self.assertRaisesRegex(release.ReleaseError, "bytes differ"):
            release.publish(self.publish_args, api)
        self.assertFalse([event for event in api.events if event[0] not in {"verify-tag", "digest"}])

    def test_missing_asset_from_published_release_never_added(self):
        release.stage(self.flags)
        api = FakeGitHub()
        release.publish(self.publish_args, api)
        del api.uploaded["example_misleading_bookworm.amd64.deb"]
        api.events.clear()
        with self.assertRaisesRegex(release.ReleaseError, "Published release is missing"):
            release.publish(self.publish_args, api)
        self.assertFalse([event for event in api.events if event[0] not in {"verify-tag", "digest"}])

    def test_complete_public_release_without_manifest(self):
        release.stage(self.flags, self.marker)
        api = FakeGitHub()
        api.release = {"id": 7, "draft": False, "prerelease": False, "immutable": False}
        api.api_digest = True
        name = "example_misleading_bookworm+amd64.deb"
        asset = api.upload(7, name, self.staged / name)
        api.starter_upload = release.MANIFEST
        api.events.clear()
        self.assertTrue(release.recovery_needed(api, self.flags.tag))
        release.publish(self.publish_args, api, self.marker)
        self.assertEqual(api.uploaded[asset["name"]], asset)
        self.assertNotIn(("upload", name), api.events)
        self.assertNotIn(("create-draft",), api.events)
        self.assertNotIn(("publish-draft",), api.events)
        self.assertIn(("delete-starter", release.MANIFEST), api.events)
        self.assertEqual(api.events[-1], ("upload", release.MANIFEST))
        self.assertFalse(release.recovery_needed(api, self.flags.tag))

    def test_unverifiable_shell_is_never_completed(self):
        release.stage(self.flags, self.marker)
        api = FakeGitHub()
        api.release = {"id": 7, "draft": False, "prerelease": False, "immutable": True}
        with self.assertRaisesRegex(release.ReleaseError, "immutable"):
            release.recovery_needed(api, self.flags.tag)
        with self.assertRaisesRegex(release.ReleaseError, "immutable"):
            release.publish(self.publish_args, api, self.marker)
        self.assertEqual(api.uploaded, {})
        api.release["immutable"] = False
        name = "example_misleading_trixie+armhf.deb"
        asset = api.upload(7, name, self.staged / name)
        api.contents[asset["id"]] = b"x" * asset["size"]
        api.events.clear()
        with self.assertRaisesRegex(release.ReleaseError, "bytes differ"):
            release.publish(self.publish_args, api, self.marker)
        self.assertFalse([event for event in api.events if event[0] not in {"verify-tag", "digest"}])

    def test_permission_error_leaves_draft_unpublished(self):
        release.stage(self.flags)
        api = FakeGitHub()
        api.reject_upload = True
        with self.assertRaisesRegex(release.ReleaseError, "contents: write"):
            release.publish(self.publish_args, api)
        self.assertTrue(api.release["draft"])
        self.assertEqual(len(api.uploaded), 0)

    def test_upload_keeps_prefix_in_display_label_only(self):
        api = release.GitHub(self.marker["url"], "fixture-token")
        name = "example_1.0.0-1+deb12u1+202612021936_amd64.deb"
        with patch.object(api, "_json") as request:
            api.upload(7, name, self.notes)
        method, endpoint = request.call_args.args
        self.assertEqual(method, "POST")
        self.assertEqual(parse_qs(urlsplit(endpoint).query), {
            "name": [name],
            "label": [f"debian-release:{name}"],
        })

    def test_asset_redirect_drops_credentials_and_rejects_other_hosts(self):
        handler = release.GitHubAssetRedirect()
        request = Request("https://api.github.com/repos/example/example/releases/assets/1",
                          headers={"Authorization": "Bearer secret"})
        request.allow_asset_redirect = True
        redirected = handler.redirect_request(request, None, 302, "", {},
                                              "https://release-assets.githubusercontent.com/asset")
        self.assertIsNone(redirected.get_header("Authorization"))
        with self.assertRaisesRegex(release.ReleaseError, "Unexpected GitHub redirect"):
            handler.redirect_request(request, None, 302, "", {}, "https://example.invalid/asset")


if __name__ == "__main__":
    unittest.main()
