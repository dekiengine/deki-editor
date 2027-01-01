#!/usr/bin/env python3
"""The steps of a release that change the repositories, for the Release button.

docs/releasing.md is the order; this does all of section 4 from a branch:

    python tools/ci/release.py stamp   --version 0.60.0 [--date 2026-12-14] [--root .]
    python tools/ci/release.py check   --version 0.60.0 --branch 0.60
    python tools/ci/release.py publish --version 0.60.0 --branch 0.60 [--plan plan.json] [--push]
    python tools/ci/release.py catalog --version 0.60.0 --plan plan.json [--parts registry,demo,site] [--push]

stamp    Sets the version in the editor's and the engine's CMakeLists.txt and
         turns each CHANGELOG.md's "## Unreleased" into "## X.Y.Z - date", in
         a checkout as it is. The release builds are made from a stamped tree,
         so they report the version they are released as.
check    Fails, saying why, when the version cannot be released from the
         branch: not bare semver, not above the last release, already tagged,
         or a branch without master in it.
publish  The code, in fresh clones (4.1 to 4.4): in deki-engine, then
         deki-editor (its submodule on the engine's release commit), then
         every registry package with commits since its last release, the
         branch goes onto the repository's default branch (fast-forward only),
         the version is set, and "X.Y.Z" is committed and tagged. Every
         package is prepared before anything is pushed, and a package that
         cannot be released (no "## Unreleased" in its changelog, a minEngine
         the release would refuse) stops it, all of them named. Writes the
         released packages to --plan. Pushes only with --push; with
         --try-push, a rehearsal also asks GitHub whether the release's
         credentials may push all of it: what the dry run checks, so that a
         green one means publishing will work. Run again after a publish that
         stopped half way, it goes on from there: what is already tagged is
         not made again.
catalog  What users see, from the plan (4.5 to 4.7): the registry lists the
         released versions, the demo moves onto them, and the website takes
         the new package list, the editor's download and what changed
         (data/changelog.json, its changelog page). --parts chooses
         which are pushed. The website needs the editor's GitHub release to
         exist, so it comes after it.

Pushing needs a token that may write to every one of those repositories, in
RELEASE_TOKEN.
"""

from __future__ import annotations

import argparse
import base64
import datetime
import fnmatch
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

ORG = "dekiengine"
SEMVER = r"\d+\.\d+\.\d+"
# How a changelog says that a release changed nothing of its own.
NOTHING_CHANGED = r"(### \w+\n)?(- )?No (engine changes|changes of its own)\b"
EDITOR_REPO = "deki-editor"
ENGINE_REPO = "deki-engine"
REGISTRY_REPO = "registry"
DEMO_REPO = "deki-demo"
SITE_REPO = "deki-web"
DOCS_REPO = "docs"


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


def problems_with(version: str, branch: str, resuming: bool = False) -> list[str]:
    """Why the version cannot be released from the branch. `resuming`: the
    engine and the editor may already have it, from a publish that stopped
    after pushing them."""
    problems: list[str] = []
    if not re.fullmatch(SEMVER, version):
        return [f"'{version}' is not a version like 0.60.0"]
    for repo in (EDITOR_REPO, ENGINE_REPO):
        released = [t for t in remote_tags(repo) if re.fullmatch(SEMVER, t)]
        if version in released and resuming:
            continue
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


def default_branch(repo: str) -> str:
    """The repository's default branch: master, or main for some."""
    out = run(["git", "ls-remote", "--symref", remote_url(repo), "HEAD"], capture=True)
    match = re.search(r"^ref: refs/heads/(\S+)\s+HEAD", out, re.M)
    if not match:
        fail(f"{repo}: could not tell its default branch")
    return match.group(1)


def configure_identity(path: Path) -> None:
    git(path, "config", "user.name", os.environ.get("RELEASE_GIT_NAME", "github-actions[bot]"))
    git(path, "config", "user.email",
        os.environ.get("RELEASE_GIT_EMAIL", "41898282+github-actions[bot]@users.noreply.github.com"))


def clone_onto_default(work: Path, repo: str, branch: str, tags: bool = False) -> tuple[Path, str, list[str]]:
    """A clone with `branch` fast-forwarded onto the default branch, the
    default branch's name, and the problem when the branch cannot go onto
    it. A repo without the branch releases its default branch as it is."""
    path = work / repo
    base = default_branch(repo)
    git(work, "clone", "--quiet", *([] if tags else ["--no-tags"]), remote_url(repo), str(path))
    configure_identity(path)
    git(path, "checkout", "--quiet", base)
    if branch != base and remote_has_branch(repo, branch):
        result = subprocess.run(["git", "merge", "--ff-only", f"origin/{branch}"], cwd=path, text=True,
                                capture_output=True)
        if result.returncode != 0:
            return path, base, [f"{repo}: {branch} does not have {base} in it, so it cannot go onto {base} as it "
                                f"is. Merge {base} into {branch} first (docs/releasing.md, step 2)."]
        print(f"{repo}: {branch} onto {base}")
    else:
        print(f"{repo}: no {branch} branch; releasing {base} as it is")
    return path, base, []


def clone_onto_master(work: Path, repo: str, branch: str) -> Path:
    """The engine's or the editor's clone, its branch onto master."""
    path, _base, problems = clone_onto_default(work, repo, branch)
    if problems:
        fail(problems[0])
    return path


def clone_default(work: Path, repo: str) -> tuple[Path, str]:
    """A clone of the default branch, to change."""
    path = work / repo
    base = default_branch(repo)
    git(work, "clone", "--quiet", "--no-tags", "--branch", base, remote_url(repo), str(path))
    configure_identity(path)
    return path, base


def api(path: str) -> object:
    request = urllib.request.Request(f"https://api.github.com{path}")
    request.add_header("Accept", "application/vnd.github+json")
    # Without a token GitHub allows few requests, shared by every job on the
    # runner's address: the workflow's own token reads where no release
    # token is given.
    token = os.environ.get("RELEASE_TOKEN", "") or os.environ.get("GITHUB_TOKEN", "")
    if token:
        request.add_header("Authorization", f"Bearer {token}")
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def ruleset_applies(ruleset: dict, ref: str, base: str) -> bool:
    names = ruleset.get("conditions", {}).get("ref_name", {})
    def matches(pattern: str) -> bool:
        if pattern == "~ALL":
            return True
        if pattern == "~DEFAULT_BRANCH":
            return ref == f"refs/heads/{base}"
        return fnmatch.fnmatchcase(ref, pattern)
    return any(matches(p) for p in names.get("include", [])) and not any(
        matches(p) for p in names.get("exclude", []))


# Rules a release's push keeps by itself: it moves a branch forward, and makes
# a new tag; it deletes and rewrites nothing.
KEPT_BY_A_RELEASE = {
    "branch": {"deletion", "non_fast_forward", "required_linear_history"},
    "tag": {"deletion", "non_fast_forward", "update"},
}


def access_problems(repo: str, base: str, version: str | None) -> list[str]:
    """What stops the token pushing the default branch (and the tag): a rule
    of the repository a release does not keep by itself, which the token may
    not bypass. Git itself checks the token may write."""
    problems: list[str] = []
    for listed in api(f"/repos/{ORG}/{repo}/rulesets?includes_parents=true"):
        ruleset = api(f"/repos/{ORG}/{repo}/rulesets/{listed['id']}")
        if ruleset.get("enforcement") != "active":
            continue
        refs = {"branch": f"refs/heads/{base}", "tag": f"refs/tags/{version}" if version else None}
        ref = refs.get(ruleset.get("target"))
        if not ref or not ruleset_applies(ruleset, ref, base):
            continue
        if all(rule.get("type") in KEPT_BY_A_RELEASE[ruleset["target"]] for rule in ruleset.get("rules", [])):
            continue
        if ruleset.get("current_user_can_bypass") not in ("always", "exempt"):
            problems.append(f"{repo}'s rule '{ruleset['name']}' stops the release from pushing "
                            f"{ref.split('/', 2)[2]}: add the release app to its bypass list "
                            f"(Settings > Rules > Rulesets > {ruleset['name']})")
    return problems


def try_push(pushes: list[tuple[Path, str, str | None]], version: str) -> None:
    """Fails, saying why, when pushing a default branch (and a tag) would be
    refused. `pushes`: each clone, its default branch, and its tag or None."""
    problems: list[str] = []
    for path, base, tag in pushes:
        repo = path.name
        refs = [base] + ([tag] if tag else [])
        result = subprocess.run(["git", "push", "--dry-run", "--quiet", "origin", *refs], cwd=path, text=True,
                                capture_output=True)
        if result.returncode != 0:
            said = (result.stderr.strip().splitlines() or ["no reason given"])[-1]
            problems.append(f"the release app or token may not push to {repo} ({said}): install the app on "
                            f"{repo}, with Contents and Workflows set to read and write")
        problems += access_problems(repo, base, tag)
    for p in problems:
        print(f"release: {p}", file=sys.stderr)
    if problems:
        sys.exit(1)
    print(f"release: the token may push {version} to " + ", ".join(p.name for p, _b, _t in pushes))


def push_problem(work: Path, repo: str) -> str | None:
    """Why the token may not push to a repository the release does not
    clone (the docs site), or None. A dry-run push of a new branch: GitHub
    checks the right to push before git would send anything."""
    probe = work / f"probe-{repo}"
    probe.mkdir(parents=True, exist_ok=True)
    git(probe, "init", "--quiet")
    configure_identity(probe)
    git(probe, "commit", "--quiet", "--allow-empty", "-m", "probe")
    result = subprocess.run(["git", "push", "--dry-run", "--quiet", remote_url(repo), "HEAD:refs/heads/deki-release-probe"],
                            cwd=probe, text=True, capture_output=True)
    if result.returncode == 0:
        return None
    said = (result.stderr.strip().splitlines() or ["no reason given"])[-1]
    return (f"the release app or token may not push to {repo} ({said}): install the app on {repo}, with "
            f"Contents set to read and write")


def commit_and_tag(path: Path, version: str) -> str:
    git(path, "commit", "--quiet", "-am", version, "-m", f"Release {version}: see CHANGELOG.md.")
    git(path, "tag", "-a", version, "-m", version)
    return git(path, "rev-parse", "HEAD", capture=True).strip()


def oldest_supported_package(engine: Path) -> str:
    text, _newline = read(engine / "CMakeLists.txt")
    match = re.search(r'set\(\s*DEKI_OLDEST_SUPPORTED_PACKAGE\s+"(' + SEMVER + r')"', text)
    if not match:
        fail(f"{ENGINE_REPO}/CMakeLists.txt: no DEKI_OLDEST_SUPPORTED_PACKAGE")
    return match.group(1)


def stamp_package_changelog(path: Path, version: str, empty_note: str | None) -> bool:
    """A package's "## Unreleased" becomes "## X.Y.Z" (packages put no date
    on the heading). Without one, `empty_note` is the section's text; False
    when there is neither."""
    text, newline = read(path)
    if re.search(r"^## " + re.escape(version) + r"[ \t]*$", text, re.M):
        return True
    stamped, count = re.subn(r"^## Unreleased[ \t]*$", f"## {version}", text, count=1, flags=re.M)
    if count != 1:
        if empty_note is None:
            return False
        section = f"## {version}\n\n{empty_note}\n\n"
        first = re.search(r"^## ", text, re.M)
        stamped = text[: first.start()] + section + text[first.start():] if first else text.rstrip("\n") + "\n\n" + section
    write(path, stamped, newline)
    return True


def prepare_package(work: Path, entry: dict, version: str, branch: str, oldest: str,
                    everyone: bool) -> tuple[dict | None, tuple[Path, str, str] | None, list[str]]:
    """One registry package: its release prepared in a clone, when it has
    commits since its last release (or `everyone`: the release moves
    DEKI_OLDEST_SUPPORTED_PACKAGE, so every package releases with it).
    Returns what the plan says about it, what to push, and its problems."""
    owner, _slash, repo = entry["repo"].partition("/")
    if owner != ORG:
        print(f"{entry['id']}: in {entry['repo']}, not {ORG}; not released here")
        return None, None, []
    path, base, problems = clone_onto_default(work / "packages", repo, branch, tags=True)
    if problems:
        return None, None, problems
    tags = [t for t in git(path, "tag", "--list", capture=True).split() if re.fullmatch(SEMVER, t)]

    def planned(commit: str) -> dict:
        meta = json.loads(git(path, "show", f"{commit}:package.json", capture=True))
        return {"id": entry["id"], "repo": entry["repo"], "commit": commit,
                "minEngine": meta.get("minEngine", ""), "requires": meta.get("requires", [])}

    if version in tags:
        commit = git(path, "rev-parse", f"{version}^{{commit}}", capture=True).strip()
        print(f"{entry['id']}: {version} is already tagged")
        return planned(commit), None, []
    last = max(tags, key=version_key) if tags else None
    # A commit that only changes the repository's CI (.github) changes nothing
    # anyone installs: the package keeps its version for it (rule 2).
    changes = int(git(path, "rev-list", "--count", f"{last}..HEAD" if last else "HEAD", "--", ".",
                      ":(exclude).github", capture=True))
    if changes == 0 and not everyone:
        print(f"{entry['id']}: nothing since {last}; keeps it")
        return None, None, []

    problems = []
    meta = json.loads((path / "package.json").read_text(encoding="utf-8"))
    min_engine = meta.get("minEngine", "")
    if not re.fullmatch(SEMVER, min_engine):
        problems.append(f"{entry['id']}: package.json has no minEngine like 0.60.0")
    elif version_key(min_engine) > version_key(version):
        problems.append(f"{entry['id']}: minEngine {min_engine} is above the release, {version}")
    elif version_key(min_engine) < version_key(oldest):
        problems.append(f"{entry['id']}: minEngine {min_engine} is below DEKI_OLDEST_SUPPORTED_PACKAGE "
                        f"({oldest}), so the new editor would refuse it: set minEngine to {oldest} or above")
    note = (f"No changes of its own: released with Deki {version}, which loads only packages of {oldest} or "
            f"later.") if changes == 0 else None
    if not stamp_package_changelog(path / "CHANGELOG.md", version, note):
        problems.append(f"{entry['id']}: {changes} commit(s) since {last}, but its CHANGELOG.md has no "
                        f"'## Unreleased' section to release")
    if problems:
        return None, None, problems
    commit = commit_and_tag(path, version)
    print(f"{entry['id']}: {version} ({changes} commit(s) since {last})")
    return planned(commit), (path, base, version), []


def cmd_publish(args: argparse.Namespace) -> None:
    if (args.push or args.try_push) and not os.environ.get("RELEASE_TOKEN"):
        fail("publishing is not set up: it needs the release app (secrets RELEASE_APP_CLIENT_ID and "
             "RELEASE_APP_KEY) or a token (RELEASE_TOKEN) that may write to every Deki repository; "
             "see docs/releasing.md")
    if not re.fullmatch(SEMVER, args.version):
        fail(f"'{args.version}' is not a version like 0.60.0")
    released = [args.version in remote_tags(r) for r in (EDITOR_REPO, ENGINE_REPO)]
    if released[0] != released[1]:
        fail(f"only one of {EDITOR_REPO} and {ENGINE_REPO} has {args.version}: tag the other by hand at its "
             f"release commit, then run the release again")
    resuming = released[0]
    problems = problems_with(args.version, args.branch, resuming=resuming)
    if problems:
        for p in problems:
            print(f"release: {p}", file=sys.stderr)
        sys.exit(1)

    work = Path(args.work or tempfile.mkdtemp(prefix="deki-release-")).resolve()
    work.mkdir(parents=True, exist_ok=True)
    (work / "packages").mkdir(exist_ok=True)
    pushes: list[tuple[Path, str, str | None]] = []

    if resuming:
        print(f"release: {ENGINE_REPO} and {EDITOR_REPO} already have {args.version}; going on with the packages")
        engine, _base = clone_default(work, ENGINE_REPO)
        git(engine, "fetch", "--quiet", "origin", f"refs/tags/{args.version}:refs/tags/{args.version}")
        git(engine, "checkout", "--quiet", args.version)
    else:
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
        pushes += [(engine, "master", args.version), (editor, "master", args.version)]
        output = os.environ.get("GITHUB_OUTPUT")
        if output:
            with open(output, "a", encoding="utf-8") as f:
                f.write(f"editor_sha={editor_sha}\n")

    # 4.4: every registry package with something to release, all prepared
    # before anything is pushed.
    oldest = oldest_supported_package(engine)
    everyone = oldest == args.version
    registry, _base = clone_default(work, REGISTRY_REPO)
    plan: list[dict] = []
    problems = []
    for entry_path in sorted((registry / "packages").glob("*.json")):
        entry = json.loads(entry_path.read_text(encoding="utf-8"))
        planned, push, found = prepare_package(work, entry, args.version, args.branch, oldest, everyone)
        problems += found
        if planned:
            plan.append(planned)
        if push:
            pushes.append(push)
    if problems:
        for p in problems:
            print(f"release: {p}", file=sys.stderr)
        fail(f"{len(problems)} package(s) cannot be released as they are; nothing was pushed")

    plan_path = Path(args.plan).resolve() if args.plan else work / "plan.json"
    plan_path.write_text(json.dumps({"version": args.version, "oldestMoves": everyone, "packages": plan},
                                    indent=2) + "\n", encoding="utf-8")
    print(f"release: {len(plan)} package(s) at {args.version}; plan in {plan_path}")

    if args.push or args.try_push:
        try_push(pushes, args.version)
    if not args.push:
        print(f"release: rehearsed in {work}; would push {args.version} to "
              + (", ".join(p.name for p, _b, _t in pushes) or "nothing"))
        return
    for path, base, tag in pushes:
        git(path, "push", "--quiet", "origin", base)
        if tag:
            git(path, "push", "--quiet", "origin", tag)
    print(f"release: pushed {args.version} to " + (", ".join(p.name for p, _b, _t in pushes) or "nothing"))


# ---------------------------------------------------------------------------
# catalog
# ---------------------------------------------------------------------------


def write_json_like(path: Path, data: object, ascii_only: bool = False) -> None:
    """JSON written as the file already is: two-space indent, its own line
    ends, with or without a final line end."""
    raw = path.read_bytes().decode("utf-8") if path.exists() else "\n"
    newline = "\r\n" if "\r\n" in raw else "\n"
    text = json.dumps(data, indent=2, ensure_ascii=ascii_only)
    if raw.endswith("\n"):
        text += "\n"
    path.write_bytes(text.replace("\n", newline).encode("utf-8"))


def commit_if_changed(path: Path, subject: str, body: str) -> bool:
    if not git(path, "status", "--porcelain", capture=True).strip():
        print(f"{path.name}: nothing to change")
        return False
    git(path, "add", "-A")
    git(path, "commit", "--quiet", "-m", subject, "-m", body)
    return True


def update_registry(registry: Path, version: str, plan: list[dict]) -> bool:
    """4.5: each released package's entry lists the version as its latest,
    with its minEngine and requires, and index.json is made again."""
    for pkg in plan:
        entry_path = registry / "packages" / f"{pkg['id']}.json"
        entry = json.loads(entry_path.read_text(encoding="utf-8"))
        if version not in entry["versions"]:
            entry["versions"].append(version)
        entry["latest"] = version
        entry["minEngine"] = pkg["minEngine"]
        entry["requires"] = pkg["requires"]
        write_json_like(entry_path, entry)
    run([sys.executable, str(registry / "build-index.py")], cwd=registry)
    ids = ", ".join(p["id"] for p in plan)
    return commit_if_changed(registry, version, f"Released with Deki {version}: {ids}.")


def update_demo(demo: Path, version: str, plan: list[dict]) -> bool:
    """4.6: the demo's packages that released move onto the version."""
    by_id = {p["id"]: p for p in plan}
    manifest_path = demo / "deki-packages.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    for pkg_id, pkg in manifest.get("packages", {}).items():
        if pkg_id in by_id and isinstance(pkg, dict) and "version" in pkg:
            pkg["version"] = version
    write_json_like(manifest_path, manifest)
    lock_path = demo / "deki-packages-lock.json"
    if lock_path.exists():
        lock = json.loads(lock_path.read_text(encoding="utf-8"))
        for pkg_id, pkg in lock.get("packages", {}).items():
            if pkg_id in by_id and isinstance(pkg, dict):
                pkg["installedVersion"] = version
                # Only what the entry already records: the editor writes the
                # rest on its next install.
                for key, value in (("commit", by_id[pkg_id]["commit"]), ("requires", by_id[pkg_id]["requires"])):
                    if key in pkg:
                        pkg[key] = value
        write_json_like(lock_path, lock)
    return commit_if_changed(demo, f"Moved the demo onto {version}", f"Its packages that released with Deki "
                             f"{version} are at {version}.")


def editor_release(version: str) -> dict | None:
    """The editor's GitHub release as the website keeps it, or None before
    it is published."""
    try:
        release = api(f"/repos/{ORG}/{EDITOR_REPO}/releases/tags/{version}")
    except urllib.error.HTTPError as error:
        if error.code == 404:
            return None
        raise
    assets = sorted(({"browser_download_url": a["browser_download_url"], "name": a["name"], "size": a["size"]}
                     for a in release.get("assets", []) if not a["name"].endswith(".sha256")),
                    key=lambda a: a["name"])
    return {"assets": assets, "tag_name": release["tag_name"]}


def changelog_sections(text: str) -> list[tuple[str, str, str]]:
    """A CHANGELOG.md's releases: version, date ("" where the heading has
    none) and text. "## Unreleased" is not one."""
    headings = list(re.finditer(r"^## (.+?)[ \t]*$", text, re.M))
    sections = []
    for i, heading in enumerate(headings):
        match = re.fullmatch(rf"({SEMVER})(?: - (\d{{4}}-\d{{2}}-\d{{2}}))?", heading.group(1))
        if match:
            end = headings[i + 1].start() if i + 1 < len(headings) else len(text)
            sections.append((match.group(1), match.group(2) or "", text[heading.end():end].strip()))
    return sections


def fetch_changelog(repo: str, version: str, pushing: bool) -> str:
    """CHANGELOG.md as `version` has it, or "" where there is none. In a
    rehearsal the version is not tagged yet: then the default branch's."""
    for query in (f"?ref={version}",) if pushing else (f"?ref={version}", ""):
        try:
            content = api(f"/repos/{repo}/contents/CHANGELOG.md{query}")["content"]
            return base64.b64decode(content).decode("utf-8").replace("\r\n", "\n")
        except urllib.error.HTTPError as error:
            if error.code != 404:
                raise
    return ""


def site_changelog(registry: Path, version: str, pushing: bool) -> dict:
    """What changed in each release of the editor, newest first: the editor,
    the engine, then the packages released with it, which have its version."""
    editor = changelog_sections(fetch_changelog(f"{ORG}/{EDITOR_REPO}", version, pushing))
    if pushing and version not in [v for v, _date, _text in editor]:
        fail(f"{EDITOR_REPO}'s CHANGELOG.md has no {version} for the website")
    releases = {v: {"version": v, "date": date, "parts": [{"ids": [EDITOR_REPO], "text": text}]}
                for v, date, text in editor}
    others = [(ENGINE_REPO, f"{ORG}/{ENGINE_REPO}", version)]
    for package in json.loads((registry / "index.json").read_text(encoding="utf-8"))["packages"]:
        others.append((package["id"], package["repo"], package["latest"]))
    for part, repo, latest in others:
        for v, _date, text in changelog_sections(fetch_changelog(repo, latest, pushing)):
            # A release without changes of its own says only that.
            if v not in releases or not text or re.match(NOTHING_CHANGED, text):
                continue
            # A change made to many packages has one text, shown once.
            parts = releases[v]["parts"]
            same = next((p for p in parts if p["text"] == text), None)
            if same:
                same["ids"].append(part)
            else:
                parts.append({"ids": [part], "text": text})
    return {"releases": sorted(releases.values(), key=lambda r: version_key(r["version"]), reverse=True)}


def update_site(site: Path, registry: Path, version: str, pushing: bool) -> bool:
    """4.7: the website's package list is the registry's index, its editor
    download is the new release, and its changelog has what changed."""
    (site / "data" / "registry.json").write_bytes((registry / "index.json").read_bytes())
    try:
        release = editor_release(version)
    except urllib.error.URLError as error:
        if pushing:
            raise
        # A rehearsal goes on without it: the release does not exist yet.
        print(f"{SITE_REPO}: could not ask GitHub for the release {version} ({error}); rehearsed without it")
        release = None
    if release is not None:
        write_json_like(site / "data" / "editor_release.json", release)
    elif pushing:
        fail(f"{EDITOR_REPO} has no GitHub release {version} yet: publish it before the website")
    else:
        print(f"{SITE_REPO}: data/editor_release.json waits for the GitHub release {version}")
    try:
        write_json_like(site / "data" / "changelog.json", site_changelog(registry, version, pushing))
    except urllib.error.URLError as error:
        if pushing:
            raise
        print(f"{SITE_REPO}: could not ask GitHub for the changelogs ({error}); rehearsed without them")
    structured = site / "layouts" / "partials" / "structured-data.html"
    if structured.exists():
        text, newline = read(structured)
        text = re.sub(r'("softwareVersion"\s+")' + SEMVER + '"', r"\g<1>" + version + '"', text)
        write(structured, text, newline)
    return commit_if_changed(site, version, f"Deki {version}: the editor's download, the package list and "
                             f"the changelog.")


def cmd_catalog(args: argparse.Namespace) -> None:
    if (args.push or args.try_push) and not os.environ.get("RELEASE_TOKEN"):
        fail("publishing is not set up: it needs the release app or a token (RELEASE_TOKEN); "
             "see docs/releasing.md")
    parts = {p.strip() for p in args.parts.split(",") if p.strip()}
    unknown = parts - {"registry", "demo", "site"}
    if unknown:
        fail(f"unknown --parts: {', '.join(sorted(unknown))}")
    plan = json.loads(Path(args.plan).read_text(encoding="utf-8"))
    if plan["version"] != args.version:
        fail(f"the plan is for {plan['version']}, not {args.version}")
    packages = plan["packages"]

    work = Path(args.work or tempfile.mkdtemp(prefix="deki-catalog-")).resolve()
    work.mkdir(parents=True, exist_ok=True)
    registry, registry_base = clone_default(work, REGISTRY_REPO)
    demo, demo_base = clone_default(work, DEMO_REPO)
    site, site_base = clone_default(work, SITE_REPO)

    # The registry is always prepared: the website copies its index.
    changed = {"registry": update_registry(registry, args.version, packages)}
    if "demo" in parts:
        changed["demo"] = update_demo(demo, args.version, packages)
    if "site" in parts:
        changed["site"] = update_site(site, registry, args.version, args.push)
    clones = {"registry": (registry, registry_base), "demo": (demo, demo_base), "site": (site, site_base)}
    pushes = [(clones[p][0], clones[p][1], None) for p in ("registry", "demo", "site") if p in parts and changed[p]]

    if args.try_push:
        # Whether the credentials may push to all three, changed or not, and
        # to the docs site, which the docs job publishes.
        problem = push_problem(work, DOCS_REPO)
        if problem:
            fail(problem)
        try_push([(path, base, None) for path, base in clones.values()], args.version)
    if not args.push:
        print(f"release: rehearsed in {work}; would push " + (", ".join(p.name for p, _b, _t in pushes) or "nothing"))
        return
    for path, base, _tag in pushes:
        git(path, "push", "--quiet", "origin", base)
    print(f"release: pushed " + (", ".join(p.name for p, _b, _t in pushes) or "nothing"))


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

    p = sub.add_parser("publish", help="the release commits and tags of the engine, the editor and the packages")
    p.add_argument("--version", required=True)
    p.add_argument("--branch", required=True)
    p.add_argument("--date", default=today)
    p.add_argument("--work", help="where to clone (default: a new temporary folder)")
    p.add_argument("--plan", help="where to write the released packages (default: <work>/plan.json)")
    p.add_argument("--editor-sha", help="the deki-editor commit that was built; stops if the branch moved")
    p.add_argument("--push", action="store_true", help="push the default branches and the tags")
    p.add_argument("--try-push", action="store_true", help="rehearse, and ask GitHub whether the push would go")
    p.set_defaults(func=cmd_publish)

    p = sub.add_parser("catalog", help="the registry, the demo and the website, from a plan")
    p.add_argument("--version", required=True)
    p.add_argument("--plan", required=True, help="what publish wrote")
    p.add_argument("--parts", default="registry,demo,site", help="which to push, comma-separated")
    p.add_argument("--work", help="where to clone (default: a new temporary folder)")
    p.add_argument("--push", action="store_true", help="push the chosen parts")
    p.add_argument("--try-push", action="store_true", help="rehearse, and ask GitHub whether the push would go")
    p.set_defaults(func=cmd_catalog)

    args = ap.parse_args(argv)
    args.func(args)


if __name__ == "__main__":
    main(sys.argv[1:])
