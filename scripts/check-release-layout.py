#!/usr/bin/env python3
# Check the release gate against explicit and flat artifact layouts, and verify
# that both release jobs download the Linux artifact into the expected directory.
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
version = (root / "VERSION").read_text().strip()
package = f"zfeed_{version}_amd64.deb"
gate = str(root / "scripts/release-asset-gate.sh")

def run(*args):
    return subprocess.run([gate, *map(str, args)], text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

with tempfile.TemporaryDirectory(prefix="zfeed-layout-") as t:
    tmp = Path(t)
    build = tmp / "build"
    (build / "DEBIAN").mkdir(parents=True)
    (build / "DEBIAN/control").write_text(
        f"Package: zfeed\nVersion: {version}\nArchitecture: amd64\n"
        "Maintainer: Example <maintainer@example.com>\nDescription: Synthetic test package\n"
    )
    deb = tmp / package
    subprocess.run(["dpkg-deb", "--root-owner-group", "--build", str(build), str(deb)],
                   check=True, stdout=subprocess.DEVNULL)

    explicit = tmp / "explicit/zfeed-release-linux"
    explicit.mkdir(parents=True)
    shutil.copy(deb, explicit / package)
    p = run(tmp / "explicit", version)
    assert p.returncode == 0, p.stderr

    flat = tmp / "flat"
    flat.mkdir()
    shutil.copy(deb, flat / package)
    p = run(flat, version)
    assert p.returncode != 0, "flat layout unexpectedly accepted"
    assert f"missing package {flat}/zfeed-release-linux/{package}" in p.stderr, p.stderr
    assert "Contents of" in p.stderr, p.stderr
    assert f"{flat}/{package}" in p.stderr.split("Contents of", 1)[1], p.stderr

    p = run(tmp / "does-not-exist", version)
    assert p.returncode != 0 and "does not exist" in p.stderr, p.stderr

    shutil.copy(deb, tmp / "explicit" / package)
    p = run(tmp / "explicit", version)
    assert p.returncode != 0 and "expected exactly one package" in p.stderr, p.stderr
    assert "Contents of" in p.stderr, p.stderr

    workflow = (root / ".github/workflows/release.yml").read_text()
    jobs = {}
    current = None
    for line in workflow.split("jobs:\n", 1)[1].splitlines(True):
        m = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", line)
        if m:
            current = m.group(1)
            jobs[current] = ""
        if current:
            jobs[current] += line

    assert "name: zfeed-release-linux\n" in jobs["linux"]
    assert "build/zfeed_*_amd64.deb" in jobs["linux"]

    for job in ("asset-gate", "publish"):
        steps = re.split(r"(?m)^      - ", jobs[job])
        downloads = [s for s in steps if "actions/download-artifact@" in s.splitlines()[0]]
        assert len(downloads) == 1, f"{job}: expected one artifact download"
        fields = dict(re.findall(r"(?m)^          ([a-z-]+):\s*(.*?)\s*$".replace("$", "$"), downloads[0]))
        assert fields.get("name") == "zfeed-release-linux", f"{job}: {fields}"
        assert fields.get("path") == "dist/zfeed-release-linux", f"{job}: {fields}"
        assert "merge-multiple" not in fields, f"{job}: {fields}"

        # A named download extracts the artifact contents directly into path.
        simulated = tmp / ("workflow-" + job)
        dest = simulated / fields["path"]
        dest.mkdir(parents=True)
        shutil.copy(deb, dest / package)
        p = run(simulated / "dist", version)
        assert p.returncode == 0, f"{job}: {p.stderr}"

    def check(text, expected):
        expected = expected.replace("@@", chr(36))
        assert expected in text, expected

    check(jobs["asset-gate"], 'scripts/release-asset-gate.sh dist "@@version"')
    publish = jobs["publish"]
    check(publish, 'scripts/sign-release.sh dist out "@@GITHUB_REF_NAME"')
    signer = (root / "scripts/sign-release.sh").read_text()
    for expected in (
        'scripts/release-asset-gate.sh "@@dist" "@@version"',
        'cp "@@dist/zfeed-release-linux/@@package" "@@out/@@package"',
        'sha256sum "@@package" > SHA256SUMS',
        '-m "@@out/SHA256SUMS" -t "zfeed @@tag SHA256SUMS"',
        '-x "@@out/SHA256SUMS.minisig"',
    ):
        check(signer, expected)
    release = publish.split('gh release create ', 1)[1]
    published = re.findall(r'"(out/[^"]+)"', release)
    d = chr(36)
    assert published == [
        "out/zfeed_" + d + "{version}_amd64.deb",
        "out/SHA256SUMS",
        "out/SHA256SUMS.minisig",
    ], published

print("release layout: OK")
