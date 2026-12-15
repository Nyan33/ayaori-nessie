# SPDX-License-Identifier: AGPL-3.0-only
"""Build a native ABI 2 processor, editor and factory bank, then test the exact ZIP."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import tempfile
import zipfile

from release import BINARY_LAYOUT, source_notice, validate_zip, verify_sources

ROOT = Path(__file__).resolve().parents[2]
NAME = "Nessie"
REPO = "ayaori-nessie"


def run(*args):
    subprocess.run([str(x) for x in args], check=True)


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT).decode().strip()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--target", required=True, choices=["linux-x86_64", "windows-x86_64"])
    target = parser.parse_args().target
    windows = platform.system() == "Windows"
    if (platform.system() not in ("Windows", "Linux") or
            platform.machine().lower() not in ("x86_64", "amd64") or
            target != ("windows-x86_64" if windows else "linux-x86_64")):
        raise SystemExit("Native x86-64 build required; no relabelled binaries")
    os.chdir(ROOT)
    head = git("rev-parse", "HEAD")
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise SystemExit("Use a clean checkout: corresponding source must match the build")
    build = ROOT / "build" / head
    if build.exists():
        raise SystemExit("Use a fresh build directory: " + str(build))
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    if windows:
        os.environ.setdefault("QT_QPA_FONTDIR", os.path.join(os.environ["SystemRoot"], "Fonts"))
    # Match the Studio compiler, runtime and Qt build. Never deploy a second Qt
    # or a platform plugin into the editor package; Studio owns QApplication.
    config = ["-G", "Visual Studio 17 2022", "-A", "x64"] if windows else []
    if os.getenv("QT_PREFIX"):
        config.append("-DCMAKE_PREFIX_PATH=" + os.environ["QT_PREFIX"])
    run("cmake", "-S", ".", "-B", build, *config, "-DCMAKE_BUILD_TYPE=Release",
        "-DNESSIE_EDITOR=ON", "-DBUILD_TESTING=ON")
    run("cmake", "--build", build, "--config", "Release", "--parallel",
        os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "3"))
    run("ctest", "--test-dir", build, "-C", "Release", "--output-on-failure", "--no-tests=error")
    bin_dir = build / "Release" if windows else build
    package = bin_dir / (NAME + ".ayplug")
    manifest = json.loads((package / "manifest.json").read_bytes())
    version = re.search(r"project\(Nessie VERSION (\d+\.\d+\.\d+) LANGUAGES", (ROOT / "CMakeLists.txt").read_text())[1]
    metadata = {"plugin": NAME, "plugin_version": version, "commit": head,
                "sdk_repository": "Nyan33/ayaori-plugin-sdk",
                "sdk_tree": git("rev-parse", "HEAD:sdk/vendor"),
                "target": target, "module_sha256": manifest["sha256"],
                "abi": manifest["abi"], "tests": "passed", "package_layout": BINARY_LAYOUT}
    dist = ROOT / "dist" / head
    dist.mkdir(parents=True, exist_ok=True)
    output = dist / f"{NAME}-{version}-{target}.ayplug.zip"
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as z:
        for path in sorted(package.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(bin_dir))
        z.write(package.with_suffix(".ayplug.sha256"), NAME + ".ayplug.sha256")
        z.writestr("BUILD.json", json.dumps(metadata, indent=2) + "\n")
        z.writestr(NAME + ".ayplug/SOURCE.txt", source_notice(REPO, head))
        z.writestr("INSTALL.txt",
            "Extract the ZIP. Keep Nessie.ayplug intact. Add its parent folder in Ayaori Studio.\n"
            "Choose Nessie in Add Instrument. Trust the processor and editor separately only\n"
            "after checking provenance. Studio supplies Qt; no other application is needed.\n"
            "Use a matching ABI 2 Studio build with the SDK 2.2 editor-state extension\n"
            "for full patch editing. This is not a VST2/VST3 or an ABI 1 module.\n"
            "See the bundled SOURCE.txt and the release page for the exact corresponding source.\n")
    output.with_name(output.name + ".sha256").write_text(
        hashlib.sha256(output.read_bytes()).hexdigest() + "  " + output.name + "\n")
    # This job has no publish secret. The separate release job never opens a DLL.
    asset = validate_zip(output, REPO, head, "v" + version, target, ROOT)
    verify_sources([asset], REPO, head, ROOT)
    with tempfile.TemporaryDirectory() as temp, zipfile.ZipFile(output) as z:
        z.extractall(temp)
        directory = Path(temp) / package.name
        for program, operand in (("parity", directory / manifest["module"]),
                                 ("state", directory / manifest["module"]),
                                 ("voice", directory / manifest["module"]),
                                 ("factory", directory / manifest["module"]),
                                 ("test_editor", directory)):
            run(bin_dir / (program + (".exe" if windows else "")), operand)
    print(json.dumps(metadata, indent=2))


if __name__ == "__main__":
    main()
