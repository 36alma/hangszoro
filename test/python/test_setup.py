"""setup.py: a beállító varázsló. Minden teszt ideiglenes mappában fut, a valódi data/config.json-hoz nem nyúl."""
import json
from types import SimpleNamespace

import pytest
from pydantic import ValidationError

from conftest import ROOT, load

setup = load("setup.py")


@pytest.fixture(autouse=True)
def project(tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    (tmp_path / "data").mkdir()
    (tmp_path / "data/config.example.json").write_bytes((ROOT / "data/config.example.json").read_bytes())
    monkeypatch.setattr("builtins.input", lambda *_: "")
    monkeypatch.setattr(setup, "clear", lambda: None)
    return tmp_path


@pytest.fixture
def answers(monkeypatch):
    """A kérdésekre sorban adott válaszok; a szöveges válasz átmegy a kérdés saját ellenőrzésén is."""
    queue = []

    def ask(_question, validate=None, **_):
        answer = queue.pop(0)
        if validate and answer is not None:
            assert validate(answer) is True, validate(answer)
        return SimpleNamespace(ask=lambda: answer)

    for kind in ("select", "text", "password", "confirm"):
        monkeypatch.setattr(setup.questionary, kind, ask)
    yield queue
    assert queue == [], "nem minden választ kérdezett meg"


DEVICE = dict(name="Díszterem", ip="10.0.0.3", hostname="diszterem", token="TITOK")


@pytest.fixture
def build():
    configure = setup.Configure(setup.DefaultConfig())
    configure.device = setup.DeviceModel(**DEVICE)
    return setup.Build(configure.defaultconfig, configure)


@pytest.fixture
def commands(monkeypatch):
    """A pio helyett: a parancsok listája, és hogy melyik bukjon el."""
    calls = SimpleNamespace(run=[], env=None, fails=None)

    def run(command, env):
        calls.run.append(command[1:])
        calls.env = env
        return SimpleNamespace(returncode=1 if calls.fails in command else 0)

    monkeypatch.setattr(setup.shutil, "which", lambda name: "pio.exe" if name == "pio" else None)
    monkeypatch.setattr(setup.subprocess, "run", run)
    return calls


# ---------- a mezők ellenőrzése ----------

@pytest.mark.parametrize("name", ["a", "Díszterem 1", "x" * 64])
def test_good_device_names(name):
    assert setup.check_device_name(f" {name} ") == name


@pytest.mark.parametrize("name", ["", "   ", "x" * 65, "a\nb", "a\x7f"])
def test_bad_device_names(name):
    with pytest.raises(ValueError):
        setup.check_device_name(name)


@pytest.mark.parametrize("name", ["a", "a-1", "x" * 32])
def test_good_hostnames(name):
    assert setup.check_hostname(name) == name


@pytest.mark.parametrize("name", ["", "-a", "a-", "x" * 33, "a b", "díszterem", "a.b", "a_b"])
def test_bad_hostnames(name):
    with pytest.raises(ValueError):
        setup.check_hostname(name)


@pytest.mark.parametrize("change", [{"ip": "10.0.0"}, {"token": " "}, {"hostname": "-"}, {"name": ""}])
def test_device_model_checks_every_field(change):
    with pytest.raises(ValidationError):
        setup.DeviceModel(**{**DEVICE, **change})


def test_prompt_check_returns_the_message():
    validate = setup.prompt_check(setup.check_not_empty)
    assert validate("x") is True
    assert validate(" ") == "Nem lehet üres"


# ---------- alapconfig ----------

def test_example_config_is_the_starting_point():
    default = setup.DefaultConfig()
    assert default.status() == "Nincs elmentve (a példa config alapján)"
    assert default.config.endpoint.port == 8766


def test_changed_value_is_checked_and_converted():
    default = setup.DefaultConfig()
    assert default.with_value("endpoint", "port", "9000").endpoint.port == 9000
    for section, key, text in (("endpoint", "port", "abc"), ("net", "ip", "10.0"), ("i2s", "bck", "x")):
        with pytest.raises(ValidationError):
            default.with_value(section, key, text)


def test_edit_and_save(project, answers):
    default = setup.DefaultConfig()
    answers += ["wifi", "ssid", "Iskola", "Vissza"]
    default.edit()
    assert default.status() == "Módosítva, még nincs mentve"
    default.save()
    assert default.status() == "Mentve"
    assert setup.DefaultConfig().config.wifi.ssid == "Iskola"


def test_the_token_is_never_saved_as_default(project):
    default = setup.DefaultConfig()
    default.config = default.with_value("endpoint", "token", "TITOK")
    default.save()
    assert "TITOK" not in (project / "data/default-config.json").read_text(encoding="utf-8")


def test_secrets_are_masked_on_screen(capsys):
    default = setup.DefaultConfig()
    default.config = default.with_value("wifi", "password", "TITOKjelszo").model_copy()
    default.config = default.with_value("endpoint", "token", "TITOKtoken")
    default.show()
    assert "TITOK" not in capsys.readouterr().out


def test_broken_saved_config_falls_back_to_the_example(project):
    (project / "data/default-config.json").write_text("{")
    default = setup.DefaultConfig()
    assert not default.saved and default.config.wifi.ssid == "IDE_IRDANEVET"


def test_unsaved_changes_are_dropped_only_after_a_question(answers):
    default = setup.DefaultConfig()
    default.config = default.with_value("wifi", "ssid", "Uj")
    default.dirty = True
    answers += ["Vissza", False, "Vissza", True]
    default()
    assert default.config.wifi.ssid == "IDE_IRDANEVET"


# ---------- config.json ----------

def test_config_json_contains_the_device(project, build):
    assert build.make_config() is True
    config = json.loads((project / "data/config.json").read_text(encoding="utf-8"))
    assert config["device"] == {"name": "Díszterem", "hostname": "diszterem"}
    assert config["net"]["ip"] == "10.0.0.3"
    assert config["endpoint"]["token"] == "TITOK"
    assert (config["i2s"]["bck"], config["i2s"]["lrck"], config["i2s"]["din"]) == (15, 17, 16)


@pytest.mark.xfail(strict=True, reason="A varázsló 1-et ír true helyett, ezt a firmware figyelmen kívül hagyja (setup.py: i2s: dict[str,int])")
def test_config_json_keeps_booleans(project, build):
    build.make_config()
    assert json.loads((project / "data/config.json").read_text(encoding="utf-8"))["i2s"]["lsbJustified"] is True


@pytest.mark.xfail(strict=True, reason="A varázsló az oled szekciót kihagyja a config.json-ból (setup.py: ConfigModel)")
def test_config_json_keeps_the_display_pins(project, build):
    build.make_config()
    assert json.loads((project / "data/config.json").read_text(encoding="utf-8"))["oled"] == {"sda": 8, "scl": 18}


def test_no_config_without_a_device(project, build):
    build.configure.device = None
    assert build.make_config() is False
    assert not (project / "data/config.json").exists()


def test_configure_asks_for_everything(answers):
    configure = setup.Configure(setup.DefaultConfig())
    answers += [DEVICE["name"], DEVICE["ip"], DEVICE["hostname"], DEVICE["token"]]
    configure()
    assert configure.device == setup.DeviceModel(**DEVICE)


def test_interrupted_configure_changes_nothing(answers):
    configure = setup.Configure(setup.DefaultConfig())
    answers += ["Terem", None]
    configure()
    assert configure.device is None


# ---------- fordítás és feltöltés ----------

def test_upload_order_and_environment(build, commands, monkeypatch):
    monkeypatch.setenv("PYTHONHOME", "rossz")
    build.port, build.mode = "COM5", "prod"
    build.upload()
    assert commands.run == [["run", "-e", "prod", "-t", target, "--upload-port", "COM5"] for target in ("uploadfs", "upload")]
    assert "PYTHONHOME" not in commands.env
    assert commands.env["PLATFORMIO_BUILD_DIR"].isascii()


def test_failed_step_stops_the_upload(build, commands, capsys):
    build.port, commands.fails = "COM5", "uploadfs"
    build.upload()
    assert len(commands.run) == 1
    assert "Kész" not in capsys.readouterr().out


def test_nothing_runs_without_a_port(build, commands):
    build.upload()
    build.monitor()
    assert commands.run == []


def test_missing_pio(build, monkeypatch, capsys):
    monkeypatch.setattr(setup.shutil, "which", lambda name: None)
    assert build.pio("run") == 1
    assert "nem található" in capsys.readouterr().out


def test_port_and_mode_are_chosen_from_the_menu(build, answers, monkeypatch):
    port = SimpleNamespace(device="COM7", description="USB JTAG")
    monkeypatch.setattr(setup.serial.tools.list_ports, "comports", lambda: [port])
    answers += ["COM7 - USB JTAG", setup.BUILD_MODES["prod"]]
    build.choose_port()
    build.choose_mode()
    assert (build.port, build.mode) == ("COM7", "prod")


def test_main_menu_exits(answers):
    answers += ["Kilépés"]
    setup.Main()()
