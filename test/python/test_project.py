"""A projekt beállításai egymással is egyeznek: platformio.ini, config_defaults.h, példa config, CI."""
import configparser
import json
import re
import subprocess

import pytest

from conftest import ROOT, load

release = load("scripts/release.py")
setup = load("setup.py")


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


INI = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=None, comment_prefixes=(";",))
INI.read_string(read("platformio.ini"))
WORKFLOW = read(".github/workflows/ci.yml")
RELEASED = {"prod": "esp32s3", "c3": "esp32c3"}


def option(env, name):
    """Egy beállítás az `extends` láncon végigkövetve, a ${...} hivatkozások nélkül."""
    section = env if env == "esp32" else f"env:{env}"
    if INI.has_option(section, name):
        return INI[section][name]
    parent = INI[section].get("extends")
    return option(parent.removeprefix("env:"), name) if parent else None


def flags(env):
    text = INI[f"env:{env}"]["build_flags"]
    if "${env:prod.build_flags}" in text:
        text += "\n" + INI["env:prod"]["build_flags"]
    return dict(re.findall(r"-D(\w+)=(\S+)", text))


def defaults():
    return dict(re.findall(r"^#define (CFG_\w+) (\S+)", read("include/config_defaults.h"), re.M))


# ---------- buildek ----------

@pytest.mark.parametrize("env, log, oled", [("dev", "1", "1"), ("prod", "0", "0"), ("hibas", "0", "0"), ("c3", "0", "0")])
def test_log_and_display_only_in_dev(env, log, oled):
    assert (flags(env)["HANGSZORO_SERIAL_LOG"], flags(env)["HANGSZORO_OLED"]) == (log, oled)


def test_only_the_broken_build_overrides_the_version():
    overriding = [section for section in INI.sections() if "HANGSZORO_VERSION" in INI[section].get("build_flags", "")]
    assert overriding == ["env:hibas"]
    with pytest.raises(release.ReleaseError):  # így véletlenül sem adható ki
        release.parse("0.0.0-hibas")


def test_c3_build_matches_the_tests():
    pins = {name: flags("c3")[f"CFG_I2S_{name}"] for name in ("BCK", "LRCK", "DIN")}
    for file in ("test/test_config_defaults/c3.cpp", "test/test_main_c3/modules.cpp"):
        assert dict(re.findall(r"#define CFG_I2S_(\w+) (\d+)", read(file))) == pins
    assert flags("c3")["CFG_WIFI_TX_POWER"] == "WIFI_POWER_8_5dBm"
    assert option("c3", "board_build.partitions") == "min_spiffs.csv"


def test_every_dependency_is_pinned():
    for section in INI.sections():
        for line in INI[section].get("lib_deps", "").split():
            assert line.startswith("${") or re.fullmatch(r"\S+@\d+\.\d+\.\d+", line), line
        platform = INI[section].get("platform")
        assert not platform or re.search(r"/55\.\d+\.\d+/|@\d+\.\d+\.\d+$", platform), platform


def test_tests_use_the_same_json_library_as_the_firmware():
    assert re.search(r"ArduinoJson@\S+", option("prod", "lib_deps"))[0] == re.search(r"ArduinoJson@\S+", option("native", "lib_deps"))[0]


# ---------- alapértékek ----------

def test_example_config_matches_the_defaults():
    example, default = json.loads(read("data/config.example.json")), defaults()
    assert [example["i2s"][pin] for pin in ("bck", "lrck", "din")] == [int(default[f"CFG_I2S_{pin}"]) for pin in ("BCK", "LRCK", "DIN")]
    assert example["i2s"]["lsbJustified"] is (default["CFG_I2S_LSBJUSTIFIED"] == "true")
    assert [example["oled"][pin] for pin in ("sda", "scl")] == [int(default["CFG_OLED_SDA"]), int(default["CFG_OLED_SCL"])]
    assert example["endpoint"]["port"] == int(default["CFG_ENDPOINT_PORT"])
    assert example["endpoint"]["path"] == default["CFG_ENDPOINT_PATH"].strip('"')


def test_wizard_accepts_the_example_config():
    setup.ConfigModel.model_validate_json(read("data/config.example.json"))


def test_wizard_offers_real_builds():
    assert all(f"env:{mode}" in INI for mode in setup.BUILD_MODES)


def test_secrets_stay_out_of_git():
    files = ["data/config.json", "data/default-config.json", "local/barmi.txt"]
    ignored = subprocess.run(["git", "check-ignore", *files], cwd=ROOT, capture_output=True, text=True).stdout.split()
    assert ignored == files
    assert subprocess.run(["git", "ls-files", *files], cwd=ROOT, capture_output=True, text=True).stdout == ""


# ---------- minden forrásfájlnak van tesztje ----------

def test_every_source_file_is_tested():
    included = set()
    for file in (ROOT / "test").rglob("*.cpp"):
        included |= set(re.findall(r'#include "(?:\.\./\.\./src/)?(\w+\.(?:cpp|h))"', file.read_text(encoding="utf-8")))
    sources = {file.name for file in (ROOT / "src").iterdir()}
    headers_with_source = {name for name in sources if name.endswith(".h") and name[:-2] + ".cpp" in sources}
    assert sources - headers_with_source - included == set()


# ---------- CI ----------

def test_ci_builds_every_environment():
    envs = {section.removeprefix("env:") for section in INI.sections() if section.startswith("env:")}
    assert set(re.findall(r"\{ env: (\w+)", WORKFLOW)) == envs - {"native"}


def test_only_the_production_builds_are_released():
    assert dict(re.findall(r"\{ env: (\w+), chip: (\w+) \}", WORKFLOW)) == RELEASED
    assert set(re.findall(r"dist/hangszoro-\$VERSION-(esp32\w+)\.bin", WORKFLOW)) == set(RELEASED.values())
    assert "board = rymcu-esp32-s3-devkitc-1" in read("platformio.ini") and "esp32c3" in option("c3", "board")


def test_ci_uses_the_pinned_platformio():
    versions = re.findall(r"pioarduino==([\d.]+)", WORKFLOW + read("requirements-dev.txt"))
    assert len(versions) == 2 and len(set(versions)) == 1


def test_ci_actions_are_pinned_and_only_the_release_can_write():
    actions = re.findall(r"uses: (\S+)", WORKFLOW)
    assert actions and all(re.fullmatch(r"[\w/-]+@[0-9a-f]{40}", action) for action in actions)
    assert WORKFLOW.count("contents: write") == 1
    assert WORKFLOW.index("contents: write") > WORKFLOW.index("\n  release:")
