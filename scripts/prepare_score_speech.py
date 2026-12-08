"""Download and verify the Windows offline speech runtime and Mandarin model."""

import hashlib
from pathlib import Path
import shutil
import sys
import tarfile
import time
from urllib.request import urlopen


SHERPA_VERSION = "v1.13.7"
SHERPA_REPO = "https://github.com/k2-fsa/sherpa-onnx"
SHERPA_RAW = f"https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/{SHERPA_VERSION}"
ONNX_RAW = "https://raw.githubusercontent.com/microsoft/onnxruntime/v1.27.1"
RUNTIME = f"sherpa-onnx-{SHERPA_VERSION}-win-x64-shared-MD-Release-no-tts-lib"
MODEL = ("https://huggingface.co/csukuangfj/"
         "sherpa-onnx-streaming-zipformer-small-ctc-zh-int8-2025-04-01/"
         "resolve/763e4e5169ede1a08c65ee03b20ee6adb797ad0a")


def digest(path):
    sha256 = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha256.update(block)
    return sha256.hexdigest()


def verified_download(destination, url, expected):
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.is_file() and digest(destination) == expected:
        return
    temp = destination.with_suffix(destination.suffix + ".pending")
    for attempt in range(3):
        try:
            with urlopen(url, timeout=45) as response, temp.open("wb") as output:
                shutil.copyfileobj(response, output)
            if digest(temp) != expected:
                raise ValueError(f"SHA-256 verification failed for {destination.name}")
            temp.replace(destination)
            return
        except (OSError, ValueError):
            temp.unlink(missing_ok=True)
            if attempt == 2:
                raise
            time.sleep(2 ** attempt)


def prepare(root):
    archive = root / f"{RUNTIME}.tar.bz2"
    verified_download(archive, f"{SHERPA_REPO}/releases/download/{SHERPA_VERSION}/{archive.name}",
                      "76fb075b8cc66d85193d542913c50e0784e1835493c4a9ae280ce8e72155d5da")
    library = root / "lib"
    library.mkdir(exist_ok=True)
    with tarfile.open(archive) as package:
        for name in ("onnxruntime.dll", "onnxruntime_providers_shared.dll",
                     "sherpa-onnx-c-api.dll", "sherpa-onnx-c-api.lib"):
            entry = package.getmember(f"{RUNTIME}/lib/{name}")
            if not entry.isfile():
                raise ValueError(f"Unexpected type for {name}")
            with package.extractfile(entry) as source, (library / name).open("wb") as destination:
                shutil.copyfileobj(source, destination)

    assets = (
        ("include/sherpa-onnx/c-api/c-api.h", f"{SHERPA_RAW}/sherpa-onnx/c-api/c-api.h",
         "426db2c6acfb51e02143aece67c45779fae699d961c7c26ccf6f1388fdeaa2df"),
        ("model/model.int8.onnx", f"{MODEL}/model.int8.onnx",
         "68c9c943840f7d9cf3e8a4970ba50f404feb5277f611fa82b7e72267786fa84a"),
        ("model/tokens.txt", f"{MODEL}/tokens.txt",
         "6fed8c6c248516f38e7faa19404b57413e8ce259f1cbc1fa4aebc86eac32fdfd"),
        ("model/sherpa-onnx-Apache-2.0.txt", f"{SHERPA_RAW}/LICENSE",
         "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"),
        ("model/onnxruntime-LICENSE.txt", f"{ONNX_RAW}/LICENSE",
         "2f07c72751aed99790b8a4869cf2311df85a860b22ded05fa22803587a48922c"),
        ("model/onnxruntime-ThirdPartyNotices.txt", f"{ONNX_RAW}/ThirdPartyNotices.txt",
         "0e07b95f3a8d6230037707c5c4a2b554d12c4cb67369669ac255635528ffcee2"),
    )
    for path, url, expected in assets:
        verified_download(root / path, url, expected)


if __name__ == "__main__":
    prepare(Path(sys.argv[1]))
