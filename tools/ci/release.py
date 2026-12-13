#!/usr/bin/env python3
"""The steps of a release that change the repositories, for the Release button.

docs/releasing.md is the order; this does the engine's and the editor's part
of it (4.2 and 4.3) from a branch:

    python tools/ci/release.py stamp   --version 0.60.0 [--date 2026-12-14] [--root .]
    python tools/ci/release.py check   --version 0.60.0 --branch 0.60
    python tools/ci/release.py publish --version 0.60.0 --branch 0.60 [--push]

stamp    Sets the version in the editor's and the engine's CMakeLists.txt and
         turns each CHANGELOG.md's "## Unreleased" into "## X.Y.Z - date", in
         a checkout as it is. The release builds are made from a stamped tree,
         so they report the version they are released as.
check    Fails, saying why, when the version cannot be released from the
         branch: not bare semver, not above the last release, already tagged,
         or a branch without master in it.
publish  In fresh clones: the branch onto master (fast-forward only), the
         stamp, a commit "X.Y.Z" and an annotated tag, first in deki-engine,
         then in deki-editor with its submodule on the engine's release
         commit. Pushes master and the tag of each only with --push;
         without it, it stops there and says what it would push, which is
         how a dry run rehearses it. With --try-push, a rehearsal also
         asks GitHub whether the token may push them: what the dry run
         checks, so that a green one means publishing will work.

Pushing needs a token that may write to both repositories, in RELEASE_TOKEN.
"""

from __future__ import annotations

import argparse
import datetime
import fnmatch
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

ORG = "dekiengine"
SEMVER = r"\d+\.\d+\.\d+"
EDITOR_REPO = "deki-editor"
ENGINE_REPO = "deki-engine"


def fail(message: str) -> None:
    print(f"release: {message}", file=sys.stderr)
    sys.exit(1)


def run(args: list[str], cwd: Path | None = None, capture: bool = False) -> str:
    """Runs a command; stops the release, with its output, when it fails."""
    shown = " ".join(a if "x-access-token" not in a else "<url with token>" for a in args)
    print(f"+ {shown}", flush=True)
    result = subprocess.run(args, cwd=cwd, text=True, capture_output=True)
    if result.returncode != 0:
        sys.stderr.write(result.stdout + result.stderr)
        fail(f"'{shown}' failed (exit {result.returncode})")
    if not capture and result.stdout.strip():
        print(result.stdout.rstrip())
    return result.stdout


def git(cwd: Path, *args: str, capture: bool = False) -> str:
    return run(["git", *args], cwd=cwd, capture=capture)


def version_key(version: str) -> tuple[int, ...]:
    return tuple(int(p) for p in version.split("."))


# ---------------------------------------------------------------------------
# stamp
# ---------------------------------------------------------------------------


def read(path: Path) -> tuple[str, str]:
    """The text with \\n line ends, and the file's own line end."""
    raw = path.read_bytes().decode("utf-8")
    newline = "\r\n" if "\r\n" in raw else "\n"
    return raw.replace("\r\n", "\n"), newline


def write(path: Path, text: str, newline: str) -> None:
    path.write_bytes(text.replace("\n", newline).encode("utf-8"))


def stamp_cmake(path: Path, project: str, version: str) -> None:
    text, newline = read(path)
    pattern = r"(project\(\s*" + re.escape(project) + r"\s+VERSION\s+)" + SEMVER
    stamped, count = re.subn(pattern, r"\g<1>" + version, text, count=1)
    if count != 1:
        fail(f"{path}: no `project({project} VERSION x.y.z)` to set")
    write(path, stamped, newline)
    print(f"{path}: {project} {version}")


def stamp_changelog(path: Path, version: str, date: str, empty_note: str | None) -> None:
    """"## Unreleased" becomes "## <version> - <date>".

    Already stamped: left as it is. No Unreleased section, or an empty one:
    `empty_note` is the section's text, or, without one, the release stops,
    as the editor's section is the release notes.
    """
    text, newline = read(path)
    if re.search(r"^## " + re.escape(version) + r"(\s|$)", text, re.M):
        print(f"{path}: already has ## {version}")
        return
    heading = f"## {version} - {date}"
    match = re.search(r"^## Unreleased[ \t]*$", text, re.M)
    if match:
        rest = text[match.end():]
        following = re.search(r"^## ", rest, re.M)
        body = rest[: following.start()] if following else rest
        if not body.strip():
            if empty_note is None:
                fail(f"{path}: the Unreleased section is empty, and it is the release notes")
            text = text[: match.start()] + heading + "\n\n" + empty_note + "\n\n" + rest.lstrip("\n")
        else:
            text = text[: match.start()] + heading + rest
    else:
        if empty_note is None:
            fail(f"{path}: no '## Unreleased' section to release")
        first = re.search(r"^## ", text, re.M)
        insert = heading + "\n\n" + empty_note + "\n\n"
        text = text[: first.start()] + insert + text[first.start():] if first else text.rstrip("\n") + "\n\n" + insert
    write(path, text, newline)
    print(f"{path}: {heading}")


def stamp_engine(root: Path, version: str, date: str) -> None:
    stamp_cmake(root / "CMakeLists.txt", "deki-engine", version)
    stamp_changelog(root / "CHANGELOG.md", version, date, f"No engine changes; released with the editor's {version}.")


def stamp_editor(root: Path, version: str, date: str) -> None:
    stamp_cmake(root / "CMakeLists.txt", "DekiEditor", version)
    stamp_changelog(root / "CHANGELOG.md", version, date, None)


def cmd_stamp(args: argparse.Namespace) -> None:
    root = Path(args.root).resolve()
    stamp_engine(root / ENGINE_REPO, args.version, args.date)
    stamp_editor(root, args.version, args.date)


# ---------------------------------------------------------------------------
# check
# ---------------------------------------------------------------------------


def remote_url(repo: str) -> str:
    token = os.environ.get("RELEASE_TOKEN", "")
    if token:
        return f"https://x-access-token:{token}@github.com/{ORG}/{repo}.git"
    return f"https://github.com/{ORG}/{repo}.git"


def remote_tags(repo: str) -> list[str]:
    out = run(["git", "ls-remote", "--tags", "--refs", remote_url(repo)], capture=True)
    return [line.split("refs/tags/", 1)[1] for line in out.splitlines() if "refs/tags/" in line]


def remote_has_branch(repo: str, branch: str) -> bool:
    out = run(["git", "ls-remote", "--heads", remote_url(repo), branch], capture=True)
    return bool(out.strip())


def problems_with(version: str, branch: str) -> list[str]:
    problems: list[str] = []
    if not re.fullmatch(SEMVER, version):
        return [f"'{version}' is not a version like 0.60.0"]
    for repo in (EDITOR_REPO, ENGINE_REPO):
        released = [t for t in remote_tags(repo) if re.fullmatch(SEMVER, t)]
        if version in released:
            problems.append(f"{repo} already has {version}: a release is never moved; release a new version")
        elif released and version_key(version) <= version_key(max(released, key=version_key)):
            problems.append(f"{repo}'s last release is {max(released, key=version_key)}; {version} is not above it")
    if not remote_has_branch(EDITOR_REPO, branch):
        problems.append(f"{EDITOR_REPO} has no branch '{branch}'")
    return problems


def cmd_check(args: argparse.Namespace) -> None:
    problems = problems_with(args.version, args.branch)
    for p in problems:
        print(f"release: {p}", file=sys.stderr)
    if problems:
        sys.exit(1)
    print(f"release: {args.version} can be released from {args.branch}")


# ---------------------------------------------------------------------------
# publish
# ---------------------------------------------------------------------------


def clone_onto_master(work: Path, repo: str, branch: str) -> Path:
    """A clone with `branch` fast-forwarded onto master. A repo without the
    branch releases its master as it is."""
    path = work / repo
    git(work, "clone", "--quiet", "--no-tags", remote_url(repo), str(path))
    git(path, "config", "user.name", os.environ.get("RELEASE_GIT_NAME", "github-actions[bot]"))
    git(path, "config", "user.email",
        os.environ.get("RELEASE_GIT_EMAIL", "41898282+github-actions[bot]@users.noreply.github.com"))
    git(path, "checkout", "--quiet", "master")
    if branch != "master" and remote_has_branch(repo, branch):
        result = subprocess.run(["git", "merge", "--ff-only", f"origin/{branch}"], cwd=path, text=True,
                                capture_output=True)
        if result.returncode != 0:
            fail(f"{repo}: {branch} does not have master in it, so it cannot go onto master as it is. "
                 f"Merge master into {branch} first (docs/releasing.md, step 2).")
        print(f"{repo}: {branch} onto master")
    else:
        print(f"{repo}: no {branch} branch; releasing master as it is")
    return path


def api(path: str) -> object:
    request = urllib.request.Request(f"https://api.github.com{path}")
    request.add_header("Accept", "application/vnd.github+json")
    request.add_header("Authorization", f"Bearer {os.environ['RELEASE_TOKEN']}")
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def ruleset_applies(ruleset: dict, ref: str) -> bool:
    names = ruleset.get("conditions", {}).get("ref_name", {})
    def matches(pattern: str) -> bool:
        if pattern == "~ALL":
            return True
        if pattern == "~DEFAULT_BRANCH":
            return ref == "refs/heads/master"
        return fnmatch.fnmatchcase(ref, pattern)
    return any(matches(p) for p in names.get("include", [])) and not any(
        matches(p) for p in names.get("exclude", []))


# Rules a release's push keeps by itself: it moves master forward, and makes a
# new tag; it deletes and rewrites nothing.
KEPT_BY_A_RELEASE = {
    "branch": {"deletion", "non_fast_forward", "required_linear_history"},
    "tag": {"deletion", "non_fast_forward", "update"},
}


def access_problems(repo: str, version: str) -> list[str]:
    """What stops the token pushing master and the tag: a rule of the
    repository a release does not keep by itself, which the token may not
    bypass. Git itself checks the token may write."""
    problems: list[str] = []
    for listed in api(f"/repos/{ORG}/{repo}/rulesets?includes_parents=true"):
        ruleset = api(f"/repos/{ORG}/{repo}/rulesets/{listed['id']}")
        if ruleset.get("enforcement") != "active":
            continue
        ref = {"branch": "refs/heads/master", "tag": f"refs/tags/{version}"}.get(ruleset.get("target"))
        if not ref or not ruleset_applies(ruleset, ref):
            continue
        if all(rule.get("type") in KEPT_BY_A_RELEASE[ruleset["target"]] for rule in ruleset.get("rules", [])):
            continue
        if ruleset.get("current_user_can_bypass") not in ("always", "exempt"):
            problems.append(f"{repo}'s rule '{ruleset['name']}' stops the release from pushing "
                            f"{ref.split('/', 2)[2]}: add the release app to its bypass list "
                            f"(Settings > Rules > Rulesets > {ruleset['name']})")
    return problems


def try_push(paths: list[Path], version: str) -> None:
    """Fails, saying why, when pushing master and the tag would be refused."""
    problems: list[str] = []
    for path in paths:
        repo = path.name
        result = subprocess.run(["git", "push", "--dry-run", "--quiet", "origin", "master", version], cwd=path,
                                text=True, capture_output=True)
        if result.returncode != 0:
            said = (result.stderr.strip().splitlines() or ["no reason given"])[-1]
            problems.append(f"the release app or token may not push to {repo} ({said}): install the app on "
                            f"{repo}, with Contents and Workflows set to read and write")
        problems += access_problems(repo, version)
    for p in problems:
        print(f"release: {p}", file=sys.stderr)
    if problems:
        sys.exit(1)
    print(f"release: the token may push master and {version} of " + " and ".join(p.name for p in paths))


def commit_and_tag(path: Path, version: str) -> str:
    git(path, "commit", "--quiet", "-am", version, "-m", f"Release {version}: see CHANGELOG.md.")
    git(path, "tag", "-a", version, "-m", version)
    return git(path, "rev-parse", "HEAD", capture=True).strip()


def cmd_publish(args: argparse.Namespace) -> None:
    problems = problems_with(args.version, args.branch)
    if problems:
        for p in problems:
            print(f"release: {p}", file=sys.stderr)
        sys.exit(1)
    if (args.push or args.try_push) and not os.environ.get("RELEASE_TOKEN"):
        fail("publishing is not set up: it needs the release app (secrets RELEASE_APP_CLIENT_ID and "
             "RELEASE_APP_KEY) or a token (RELEASE_TOKEN) that may write to deki-engine and deki-editor; "
             "see docs/releasing.md")

    work = Path(args.work or tempfile.mkdtemp(prefix="deki-release-")).resolve()
    work.mkdir(parents=True, exist_ok=True)

    editor = clone_onto_master(work, EDITOR_REPO, args.branch)
    engine = clone_onto_master(work, ENGINE_REPO, args.branch)

    # What is released is what was built and checked: the branch may not
    # have moved since, in either repository.
    editor_head = git(editor, "rev-parse", "HEAD", capture=True).strip()
    if args.editor_sha and editor_head != args.editor_sha:
        fail(f"{EDITOR_REPO}'s {args.branch} moved since it was built ({args.editor_sha[:12]}, now "
             f"{editor_head[:12]}): run the release again")
    pointer = git(editor, "ls-tree", "HEAD", "deki-engine", capture=True).split()[2]
    engine_head = git(engine, "rev-parse", "HEAD", capture=True).strip()
    if engine_head != pointer:
        fail(f"{EDITOR_REPO} builds with {ENGINE_REPO} {pointer[:12]}, but {ENGINE_REPO}'s {args.branch} "
             f"(or master) is at {engine_head[:12]}: point the submodule at the engine's branch and push")

    # 4.2: the engine.
    stamp_engine(engine, args.version, args.date)
    engine_sha = commit_and_tag(engine, args.version)

    # 4.3: the editor, its submodule on the engine's release commit.
    stamp_editor(editor, args.version, args.date)
    git(editor, "update-index", "--cacheinfo", f"160000,{engine_sha},deki-engine")
    editor_sha = commit_and_tag(editor, args.version)

    if args.push or args.try_push:
        try_push([engine, editor], args.version)
    if not args.push:
        print(f"release: rehearsed in {work}; would push master and {args.version} of {ENGINE_REPO} "
              f"({engine_sha[:12]}) and of {EDITOR_REPO} ({editor_sha[:12]})")
        return
    for path in (engine, editor):
        git(path, "push", "--quiet", "origin", "master")
        git(path, "push", "--quiet", "origin", args.version)
    print(f"release: pushed {args.version} of {ENGINE_REPO} and {EDITOR_REPO}")
    output = os.environ.get("GITHUB_OUTPUT")
    if output:
        with open(output, "a", encoding="utf-8") as f:
            f.write(f"editor_sha={editor_sha}\n")


def main(argv: list[str]) -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)
    today = datetime.date.today().isoformat()

    p = sub.add_parser("stamp", help="set the version in a checkout")
    p.add_argument("--version", required=True)
    p.add_argument("--date", default=today)
    p.add_argument("--root", default=".")
    p.set_defaults(func=cmd_stamp)

    p = sub.add_parser("check", help="whether the version can be released from the branch")
    p.add_argument("--version", required=True)
    p.add_argument("--branch", required=True)
    p.set_defaults(func=cmd_check)

    p = sub.add_parser("publish", help="the engine's and editor's release commits and tags")
    p.add_argument("--version", required=True)
    p.add_argument("--branch", required=True)
    p.add_argument("--date", default=today)
    p.add_argument("--work", help="where to clone (default: a new temporary folder)")
    p.add_argument("--editor-sha", help="the deki-editor commit that was built; stops if the branch moved")
    p.add_argument("--push", action="store_true", help="push master and the tags")
    p.add_argument("--try-push", action="store_true", help="rehearse, and ask GitHub whether the push would go")
    p.set_defaults(func=cmd_publish)

    args = ap.parse_args(argv)
    args.func(args)


if __name__ == "__main__":
    main(sys.argv[1:])
