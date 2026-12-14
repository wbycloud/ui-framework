"""Stage a priced assistant distribution from a matching, immutable delivery."""

import argparse
from datetime import date, datetime, timezone
from hashlib import sha256
import json
from pathlib import Path
import re
import shutil


REQUIRED = {
    "dist/framework_host.exe",
    "dist/ui_framework.dll",
    "dist/xuanshu_br2_meter.exe",
    "dist/README.md",
}
PRICING = "https://api-docs.deepseek.com/quick_start/pricing/"
RESPONSES = "https://api-docs.deepseek.com/api/create-response/"
PRICE_PATH = "dist/assistant-release.json"


def file_record(root, path):
    data = (root / path).read_bytes()
    return {"path": path, "bytes": len(data), "sha256": sha256(data).hexdigest().upper()}


def distribution(root):
    return [file_record(root, path.relative_to(root).as_posix())
            for path in sorted((root / "dist").rglob("*")) if path.is_file()]


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def unique_object(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("Duplicate key in release descriptor")
    return result


def validate_price(path, today):
    raw = path.read_bytes()
    if not 0 < len(raw) <= 8192 or b"\x00" in raw:
        raise ValueError("Assistant release descriptor exceeds the host file limits or is empty")
    descriptor = json.loads(raw.decode("utf-8"), object_pairs_hook=unique_object)
    if not isinstance(descriptor, dict) or type(descriptor.get("version")) is not int or descriptor["version"] != 1:
        raise ValueError("Invalid assistant release descriptor version")
    price = descriptor.get("price")
    required = {
        "model": "deepseek-flash",
        "model_version": "DeepSeek-V4.1-Flash-1017",
        "protocol": "deepseek-responses-v1",
        "meter_profile": "deepseek-v41-responses-1017-v1",
        "pricing_source": PRICING,
        "protocol_source": RESPONSES,
    }
    if not isinstance(price, dict) or any(price.get(key) != value for key, value in required.items()):
        raise ValueError("Price does not match the supported model, protocol, meter or official sources")
    for key in ("input_nano_usd_per_token", "output_nano_usd_per_token"):
        rate = price.get(key)
        if type(rate) is not int or not 0 < rate <= 1_000_000:
            raise ValueError(f"Invalid {key}")
    version = price.get("version", "")
    match = re.fullmatch(r"release-until-([0-9]{8})-[a-zA-Z0-9_.-]+", version)
    if not match or len(version) > 64:
        raise ValueError("Missing or invalid release-until price version")
    expiry = datetime.strptime(match[1], "%Y%m%d").date()
    verified = date.fromisoformat(price["verified_utc"])
    if price["verified_utc"] != verified.isoformat() or not verified <= today < expiry:
        raise ValueError(f"Price must be verified and current. Today {today}, expiry {expiry} at 00:00 UTC")
    return raw


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="Root with dist, delivery-identity.json and distribution-files.json")
    parser.add_argument("base_sha256", help="Expected SHA-256 of delivery-identity.json")
    parser.add_argument("descriptor", type=Path, help="Reviewed assistant-release.json")
    parser.add_argument("readme", type=Path, help="Usage instructions for the new delivery")
    parser.add_argument("destination", type=Path, help="New delivery directory")
    args = parser.parse_args()

    base = args.base.resolve(strict=True)
    target = args.destination.resolve()
    if target == base or base in target.parents:
        parser.error("Destination must be outside the base delivery")
    try:
        identity = file_record(base, "delivery-identity.json")
        if identity["sha256"] != args.base_sha256.upper():
            raise ValueError("Base delivery identity does not match")
        identity_json = json.loads((base / identity["path"]).read_bytes())
        manifest = file_record(base, "distribution-files.json")
        if identity_json["distribution"] != manifest:
            raise ValueError("Base distribution manifest identity does not match")
        expected = json.loads((base / manifest["path"]).read_bytes())
        actual = {item["path"]: item for item in distribution(base)}
        if len(expected) != len(actual) or any(actual.get(item["path"]) != item for item in expected):
            raise ValueError("Base distribution files do not match the manifest")
        if not REQUIRED <= actual.keys():
            raise ValueError("Base distribution lacks the production host, runtime, meter or instructions")
        descriptor = validate_price(args.descriptor, datetime.now(timezone.utc).date())
        readme = args.readme.read_text(encoding="utf-8")

        target.mkdir()
        shutil.copytree(base / "dist", target / "dist")
        (target / PRICE_PATH).write_bytes(descriptor)
        (target / "dist/README.md").write_text(readme, encoding="utf-8")
        staged = distribution(target)
        allowed_changes = {PRICE_PATH, "dist/README.md"}
        if {item["path"]: item for item in staged if item["path"] not in allowed_changes} != {
            path: item for path, item in actual.items() if path not in allowed_changes
        }:
            raise ValueError("A production file changed during staging")
        write_json(target / "distribution-files.json", staged)
        write_json(target / "base-match.json", {
            "base": base.name,
            "identity": identity,
            "distribution": manifest,
            "unchanged_files": len(actual.keys() - allowed_changes),
            "release_files": [item for item in staged if item["path"] in allowed_changes],
        })
    except (OSError, TypeError, ValueError, KeyError) as error:
        parser.error(str(error))
    print(f"Staged {len(staged)} files at {target}")


if __name__ == "__main__":
    main()
