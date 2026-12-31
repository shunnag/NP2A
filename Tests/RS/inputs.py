"""Read hash-pinned inputs for isolated PC-98 guest tests.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def inputs(manifest, cache, fetch):
    entries = [line.split() for line in manifest.read_text().splitlines()
               if line and not line.startswith("#")]
    if fetch:
        cache.mkdir(parents=True, exist_ok=True)

    def read(item):
        digest, name, url = item
        path = cache / name
        if not path.is_file():
            require(fetch, f"Missing {path}. Pass --fetch to download the pinned inputs.")
            with tempfile.NamedTemporaryFile(dir=cache) as tmp:
                subprocess.run(["curl", "-q", "--fail", "--silent", "--show-error", "--location",
                                "--proto", "=https", "--retry", "2", "--max-time", "300",
                                "-o", tmp.name, url], check=True)
                require(hashlib.sha256(Path(tmp.name).read_bytes()).hexdigest() == digest,
                        f"Unexpected SHA-256 for {url}")
                # Never replace a cache entry which appeared during the download.
                try:
                    os.link(tmp.name, path)
                except FileExistsError:
                    pass
        data = path.read_bytes()
        require(hashlib.sha256(data).hexdigest() == digest, f"Unexpected SHA-256 for {path}")
        return name, data

    with ThreadPoolExecutor(max_workers=4) as pool:
        return dict(pool.map(read, entries))
