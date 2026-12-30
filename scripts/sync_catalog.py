#!/usr/bin/env python3
"""BraveStore Catalog Sync & Bulk Repo Ingest Script (stdlib-only Python 3).

Usage:
    python3 scripts/sync_catalog.py [--consume-bulk]

Environment variables:
    GITHUB_TOKEN         Optional GitHub token (recommended in Actions for 5000 req/hr)
    EXTRA_REPOS          Optional comma/newline separated owner/repo[ | Category] list
    GITHUB_STEP_SUMMARY  Optional GitHub Actions summary file path
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import os
import re
import sys
import urllib.error
import urllib.request
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
CATALOG_DIR = ROOT / "catalog"
REPOS_PATH = CATALOG_DIR / "repos.json"
INDEX_PATH = CATALOG_DIR / "index.json"
BULK_TXT_PATH = CATALOG_DIR / "bulk-add.txt"

VALID_CATEGORIES = {
    "launcher": "Launcher",
    "emulator": "Emulator",
    "emulation": "Emulator",
    "cfw-kaihen": "CFW-kaiHEN",
    "kaihen": "CFW-kaiHEN",
    "tool": "Tool",
    "media": "Media",
    "streaming": "Media",
}

USER_AGENT = "BraveStore-CatalogSync/0.3"
TOKEN = os.environ.get("GITHUB_TOKEN", "").strip()


def api_get_json(url: str) -> tuple[Any | None, str]:
    headers = {
        "User-Agent": USER_AGENT,
        "Accept": "application/vnd.github+json",
    }
    if TOKEN and "api.github.com" in url:
        headers["Authorization"] = f"Bearer {TOKEN}"
    req = urllib.request.Request(url, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=25) as resp:
            return json.loads(resp.read().decode("utf-8")), ""
    except urllib.error.HTTPError as e:
        return None, f"HTTP {e.code}: {e.reason}"
    except Exception as e:
        return None, str(e)


def normalize_repo(raw: str) -> str:
    s = raw.strip()
    for prefix in ("https://github.com/", "http://github.com/", "github.com/"):
        if s.lower().startswith(prefix):
            s = s[len(prefix):]
    s = s.strip("/")
    if s.endswith(".git"):
        s = s[:-4]
    parts = s.split("/")
    if len(parts) != 2 or not parts[0] or not parts[1]:
        return ""
    if not re.match(r"^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$", s):
        return ""
    return s


def make_repo_id(owner_repo: str) -> str:
    out = re.sub(r"[^A-Za-z0-9._-]", "_", owner_repo.lower())
    return out[:60]


def normalize_category(raw: str | None) -> str | None:
    if not raw:
        return None
    return VALID_CATEGORIES.get(raw.strip().lower())


def parse_bulk_lines(text: str) -> tuple[list[tuple[str, str | None]], list[str]]:
    """Returns (entries, comment_lines)."""
    entries: list[tuple[str, str | None]] = []
    comments: list[str] = []
    for raw_line in text.splitlines():
        stripped = raw_line.strip()
        if not stripped or stripped.startswith("#"):
            comments.append(raw_line)
            continue
        clean = raw_line.split("#", 1)[0].strip()
        if not clean:
            comments.append(raw_line)
            continue
        if "|" in clean:
            repo_part, cat_part = clean.split("|", 1)
            repo = normalize_repo(repo_part)
            if repo:
                entries.append((repo, normalize_category(cat_part)))
        else:
            for tok in re.split(r"[\s,;]+", clean):
                repo = normalize_repo(tok)
                if repo:
                    entries.append((repo, None))
    return entries, comments


def auto_detect_repo(owner_repo: str, cat_override: str | None) -> tuple[dict[str, Any] | None, str]:
    releases, err = api_get_json(f"https://api.github.com/repos/{owner_repo}/releases?per_page=8")
    if not isinstance(releases, list) or not releases:
        return None, err or "No GitHub releases found"

    chosen_asset = ""
    is_nro = False
    is_kaihen = False
    has_pre = False
    checksum_asset = ""

    for rel in releases:
        if rel.get("draft"):
            continue
        assets = rel.get("assets") or []
        for a in assets:
            an = a.get("name", "")
            if an.lower() in ("sha256sums", "sha256sums.txt"):
                checksum_asset = an
        for a in assets:
            an = a.get("name", "")
            if an.lower().endswith(".nro"):
                chosen_asset = an
                is_nro = True
                has_pre = bool(rel.get("prerelease"))
                break
        if chosen_asset:
            break
        for a in assets:
            an = a.get("name", "")
            low = an.lower()
            if low.endswith(".zip") and not any(x in low for x in ("macos", "windows", "linux", "switch1")):
                chosen_asset = an
                is_nro = False
                is_kaihen = ("kaihen" in low) or ("kaihen" in owner_repo.lower())
                has_pre = bool(rel.get("prerelease"))
                break
        if chosen_asset:
            break

    if not chosen_asset:
        return None, "No .nro or .zip asset in releases"

    repo_name = owner_repo.split("/", 1)[1]
    if is_nro:
        cfg: dict[str, Any] = {
            "id": make_repo_id(owner_repo),
            "name": repo_name,
            "repo": owner_repo,
            "category": cat_override or "Tool",
            "include_prereleases": has_pre,
            "asset_pattern": "*.nro",
            "install_mode": "direct_nro",
            "target_path": f"/switch/{chosen_asset}",
            "detect_path": f"switch/{chosen_asset}",
            "exclude_patterns": [],
            "checksum_asset": checksum_asset,
            "hot_reload_after": False,
        }
    elif is_kaihen:
        cfg = {
            "id": make_repo_id(owner_repo),
            "name": repo_name,
            "repo": owner_repo,
            "category": cat_override or "CFW-kaiHEN",
            "include_prereleases": has_pre,
            "asset_pattern": "*.zip",
            "install_mode": "kaihen_pkg",
            "target_path": "/",
            "detect_path": "kaihen/bin/hen/main",
            "exclude_patterns": [],
            "checksum_asset": checksum_asset,
            "hot_reload_after": True,
        }
    else:
        cfg = {
            "id": make_repo_id(owner_repo),
            "name": repo_name,
            "repo": owner_repo,
            "category": cat_override or "Tool",
            "include_prereleases": has_pre,
            "asset_pattern": "*.zip",
            "install_mode": "zip_extract",
            "target_path": "/",
            "exclude_patterns": ["*.cfg", "prod.keys"],
            "checksum_asset": checksum_asset,
            "hot_reload_after": False,
        }
    return cfg, ""


def glob_match_ci(pattern: str, text: str) -> bool:
    return fnmatch.fnmatchcase(text.lower(), pattern.lower())


def match_release(releases: list[dict[str, Any]], cfg: dict[str, Any], allow_pre: bool) -> dict[str, Any] | None:
    pat = cfg.get("asset_pattern", "*.nro")
    csum_pat = cfg.get("checksum_asset", "")
    for rel in releases:
        if rel.get("draft"):
            continue
        is_pre = bool(rel.get("prerelease"))
        if is_pre and not allow_pre:
            continue
        assets = rel.get("assets") or []
        matched = None
        checksum_url = ""
        for a in assets:
            an = a.get("name", "")
            if not matched and glob_match_ci(pat, an):
                matched = a
            if not checksum_url:
                if csum_pat and glob_match_ci(csum_pat, an):
                    checksum_url = a.get("browser_download_url", "")
                elif not csum_pat and an.lower() in ("sha256sums", "sha256sums.txt"):
                    checksum_url = a.get("browser_download_url", "")
        if not matched:
            continue
        dl = matched.get("browser_download_url", "")
        tag = rel.get("tag_name", "")
        if not dl or not tag:
            continue
        digest = matched.get("digest") or ""
        sha256 = digest[7:].lower() if digest.startswith("sha256:") and len(digest) == 71 else ""
        body = (rel.get("body") or "").replace("\r", "")
        body = re.sub(r"\n{3,}", "\n\n", body)[:2048]
        return {
            "tag": tag,
            "release_name": (rel.get("name") or "")[:120],
            "prerelease": is_pre,
            "published_at": (rel.get("published_at") or "")[:10],
            "asset_name": matched.get("name", "")[:120],
            "asset_size": int(matched.get("size") or 0),
            "download_url": dl,
            "asset_sha256": sha256,
            "checksum_url": checksum_url,
            "changelog": body,
        }
    return None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--consume-bulk", action="store_true",
                        help="Ingest catalog/bulk-add.txt & EXTRA_REPOS into catalog/repos.json")
    args = parser.parse_args()

    if not REPOS_PATH.exists():
        print(f"Missing {REPOS_PATH}", file=sys.stderr)
        return 1

    catalog = json.loads(REPOS_PATH.read_text(encoding="utf-8"))
    repos: list[dict[str, Any]] = catalog.get("repos", [])
    existing_ids = {r["id"] for r in repos}
    existing_repos = {r["repo"].lower() for r in repos}

    added_list: list[str] = []
    skipped_list: list[str] = []
    failed_list: list[str] = []

    if args.consume_bulk:
        queue_entries: list[tuple[str, str | None]] = []
        comments: list[str] = []
        if BULK_TXT_PATH.exists():
            parsed, comments = parse_bulk_lines(BULK_TXT_PATH.read_text(encoding="utf-8"))
            queue_entries.extend(parsed)
        extra_env = os.environ.get("EXTRA_REPOS", "").strip()
        if extra_env:
            parsed_extra, _ = parse_bulk_lines(extra_env.replace("\\n", "\n"))
            queue_entries.extend(parsed_extra)

        for owner_repo, cat_override in queue_entries:
            if owner_repo.lower() in existing_repos:
                skipped_list.append(owner_repo)
                continue
            cfg, err = auto_detect_repo(owner_repo, cat_override)
            if not cfg:
                failed_list.append(f"{owner_repo} ({err})")
                continue
            base_id = cfg["id"]
            suffix = 2
            while cfg["id"] in existing_ids:
                cfg["id"] = f"{base_id}_{suffix}"
                suffix += 1
            repos.append(cfg)
            existing_ids.add(cfg["id"])
            existing_repos.add(owner_repo.lower())
            added_list.append(f"{owner_repo} [{cfg['category']}]")

        if added_list or skipped_list:
            catalog["repos"] = repos
            REPOS_PATH.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
            if BULK_TXT_PATH.exists():
                keep_failed = [f.split(" (", 1)[0] for f in failed_list]
                new_bulk = "\n".join(comments).rstrip() + "\n"
                if keep_failed:
                    new_bulk += "\n# Failed entries (check owner/repo & releases):\n"
                    new_bulk += "\n".join(f"# {x}" for x in keep_failed) + "\n"
                BULK_TXT_PATH.write_text(new_bulk, encoding="utf-8")

    # Fetch releases for unique GitHub repos in catalog (reuses response for multi-entry repos like Olmectron/nx2-flow)
    rel_cache: dict[str, list[dict[str, Any]] | None] = {}
    releases_map: dict[str, dict[str, Any]] = {}
    index_ok = 0
    index_miss = 0

    for cfg in repos:
        rid = cfg["id"]
        owner_repo = cfg["repo"]
        key = owner_repo.lower()
        if key not in rel_cache:
            data, err = api_get_json(f"https://api.github.com/repos/{owner_repo}/releases?per_page=8")
            rel_cache[key] = data if isinstance(data, list) else None
            if err:
                print(f"[warn] {owner_repo}: {err}")
        rels = rel_cache[key]
        if not rels:
            index_miss += 1
            continue
        allow_pre = bool(cfg.get("include_prereleases", False))
        info = match_release(rels, cfg, allow_pre)
        if not info and not allow_pre:
            info = match_release(rels, cfg, True)
        if info:
            releases_map[rid] = info
            index_ok += 1
        else:
            index_miss += 1

    index_obj = {
        "schema_version": 1,
        "generated_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "repo_count": len(repos),
        "indexed_count": index_ok,
        "releases": releases_map,
    }
    INDEX_PATH.write_text(json.dumps(index_obj, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    summary_lines = [
        "### BraveStore Catalog Sync Summary",
        f"- Total repos in `catalog/repos.json`: **{len(repos)}**",
        f"- Indexed releases in `catalog/index.json`: **{index_ok}** (missing/skipped: {index_miss})",
    ]
    if added_list:
        summary_lines.append(f"- Added from bulk queue (**{len(added_list)}**): " + ", ".join(added_list))
    if skipped_list:
        summary_lines.append(f"- Duplicates skipped (**{len(skipped_list)}**): " + ", ".join(skipped_list))
    if failed_list:
        summary_lines.append(f"- Failed to detect (**{len(failed_list)}**): " + ", ".join(failed_list))

    summary_md = "\n".join(summary_lines) + "\n"
    print(summary_md)
    step_summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if step_summary:
        with open(step_summary, "a", encoding="utf-8") as sf:
            sf.write(summary_md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
