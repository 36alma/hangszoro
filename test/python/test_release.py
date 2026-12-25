"""scripts/release.py: egy verziószám egyetlen firmware-t jelent."""
import hashlib
import subprocess

import pytest

from conftest import load

release = load("scripts/release.py")


# ---------- verzió ----------

@pytest.mark.parametrize("version, parts", [("1.0.0", (1, 0, 0)), ("0.10.2", (0, 10, 2))])
def test_versions(version, parts):
    assert release.parse(version) == parts


@pytest.mark.parametrize("version", ["1.0", "1.0.0.0", "v1.0.0", "01.0.0", "1.0.0-beta", "1.0.0 ", "", "1.0.0\n", "0.0.0-hibas"])
def test_bad_versions(version):
    with pytest.raises(release.ReleaseError):
        release.parse(version)


def test_the_projects_own_version_is_releasable():
    release.parse(release.current_version())


# ---------- kell-e kiadás ----------

class Repo:
    def __init__(self, root):
        self.root = root
        self.git("init", "-q")
        for folder in ("src", "include"):
            (root / folder).mkdir()
        self.version("1.0.0")
        self.commit("src/main.cpp", "1")

    def git(self, *args):
        identity = ["-c", "user.name=teszt", "-c", "user.email=teszt@example.invalid", "-c", "commit.gpgsign=false", "-c", "tag.gpgsign=false"]
        subprocess.run(["git", *identity, *args], cwd=self.root, check=True, capture_output=True)

    def version(self, text):
        (self.root / "include/version.h").write_text(f'#ifndef HANGSZORO_VERSION\n#define HANGSZORO_VERSION "{text}"\n#endif\n')

    def commit(self, name, text):
        (self.root / name).write_text(text)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "x")

    def plan(self):
        return release.plan(self.root)


@pytest.fixture
def repo(tmp_path):
    return Repo(tmp_path)


def test_new_version_is_released(repo):
    assert repo.plan() is True


def test_released_version_is_not_released_again(repo):
    repo.git("tag", "v1.0.0")
    assert repo.plan() is False
    repo.commit("README.md", "a leírás nem firmware")
    assert repo.plan() is False


@pytest.mark.parametrize("name", ["src/main.cpp", "src/Uj.cpp", "include/config_defaults.h", "platformio.ini"])
def test_changed_firmware_cannot_reuse_the_version(repo, name):
    repo.git("tag", "v1.0.0")
    repo.commit(name, "2")
    with pytest.raises(release.ReleaseError, match="1.0.0 már ki van adva"):
        repo.plan()
    repo.version("1.0.1")
    repo.commit("README.md", "x")
    assert repo.plan() is True


def test_version_cannot_go_backwards(repo):
    repo.git("tag", "v1.10.0")
    repo.version("1.9.0")
    with pytest.raises(release.ReleaseError, match="régebbi a már kiadott 1.10.0"):
        repo.plan()


def test_other_tags_are_ignored(repo):
    for tag in ("v2", "v9.9.9-proba", "regi", "9.9.9"):
        repo.git("tag", tag)
    assert repo.plan() is True


def test_missing_or_doubled_version(repo):
    file = repo.root / "include/version.h"
    text = file.read_text()
    for content in ("", text + text):
        file.write_text(content)
        with pytest.raises(release.ReleaseError, match="pontosan egy"):
            repo.plan()


# ---------- a kész fájl ----------

def image(chip_id=9, version="1.2.3", size=1000, marker=None):
    data = bytearray(size)
    data[0], data[23] = 0xE9, 1
    data[12:14] = chip_id.to_bytes(2, "little")
    text = f"HANGSZORO_FW={version};".encode() if marker is None else marker
    data[100:100 + len(text)] = text
    return bytes(data) + hashlib.sha256(data).digest()


def test_good_images():
    release.check_image(image(), "esp32s3", "1.2.3")
    release.check_image(image(chip_id=5), "esp32c3", "1.2.3")


def damaged():
    data = bytearray(image())
    data[500] ^= 1
    return bytes(data)


@pytest.mark.parametrize("data, chip, message", [
    (b"", "esp32s3", "nem ESP32"),
    (b"MZ" + image()[2:], "esp32s3", "nem ESP32"),
    (image(chip_id=5), "esp32s3", "nem esp32s3"),
    (image(chip_id=9), "esp32c3", "nem esp32c3"),
    (image(size=3342336), "esp32s3", "nem fér el"),
    (image(chip_id=5, size=1966080), "esp32c3", "nem fér el"),
    (damaged(), "esp32s3", "sérült"),
    (image()[:-1], "esp32s3", "sérült"),
    (image(version="1.2.4"), "esp32s3", "nem 1.2.3"),
    (image(version="0.0.0-hibas"), "esp32s3", "nem 1.2.3"),
    (image(marker=b""), "esp32s3", "nem 1.2.3"),
    (image(marker=b"HANGSZORO_FW=1.2.3;HANGSZORO_FW=1.2.3;"), "esp32s3", "nem 1.2.3"),
])
def test_bad_images(data, chip, message):
    with pytest.raises(release.ReleaseError, match=message):
        release.check_image(data, chip, "1.2.3")


# ---------- parancssor ----------

def test_plan_tells_github_the_result(monkeypatch, tmp_path, capsys):
    output = tmp_path / "output"
    monkeypatch.setenv("GITHUB_OUTPUT", str(output))
    monkeypatch.setattr(release, "current_version", lambda: "1.2.3")
    for needed, text in ((True, "true"), (False, "false")):
        output.write_text("")
        monkeypatch.setattr(release, "plan", lambda: needed)
        assert release.main(["plan"]) == 0
        assert output.read_text() == f"version=1.2.3\nneeded={text}\n"


def test_errors_fail_the_run(monkeypatch, tmp_path, capsys):
    bad = tmp_path / "x.bin"
    bad.write_bytes(b"x" * 100)
    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    assert release.main(["image", str(bad), "--chip", "esp32s3"]) == 1
    assert capsys.readouterr().out.startswith("HIBA: ")
    monkeypatch.setenv("GITHUB_ACTIONS", "true")
    assert release.main(["image", str(bad), "--chip", "esp32s3"]) == 1
    assert capsys.readouterr().out.startswith("::error::")
