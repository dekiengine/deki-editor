# Releasing

How a Deki release goes out: the editor and the engine, the packages, the
registry, the demo and the docs, in an order that never offers anyone
something their editor cannot use. Follow it top to bottom; every step names
the command.

The rules behind it are in [COMPATIBILITY.md](../COMPATIBILITY.md). This page
is how to apply them.

## The promise to current users

A release must not break a project that is not touched. That comes down to
five rules:

1. **A project changes only when its owner updates it.** Projects pin package
   versions in `deki-packages.json`; a device's platform is the project's own
   copy, which takes a package's new version only on **Update**. Nothing in
   a release edits someone's project.
2. **A package releases only when it changed.** An unchanged package keeps
   its version and its `minEngine`, and keeps working with the new editor.
3. **`DEKI_OLDEST_SUPPORTED_PACKAGE` moves only when a release breaks
   packages** (a `kDekiReflectionAbiVersion` bump, or a change to what
   packages compile against). Moving it makes every older package refuse to
   load, so every package must then release with it.
4. **A package that needs something new says so in `minEngine`.** `requires`
   names packages but no versions, so `minEngine` is what stops an older
   editor from mixing a new package with old ones and failing to compile
   with nothing naming the cause. An editor that is too old refuses the
   package with "needs engine X or newer" instead.
5. **The editor goes out before the packages that need it**, and the
   registry after them, so that message always has a download to point at.
   A release that moves `DEKI_OLDEST_SUPPORTED_PACKAGE` cannot keep this
   fully; see 4.3.

And one for whoever adds a package:

6. **A new package is optional for everyone who does not use it.** Another
   package that can work with it names it in a feature's `requires` and
   checks for it with `__has_include` (see [platforms.md](platforms.md),
   "Features that need other packages"); the device or project that uses it
   brings it. Only add it to a package's own `requires` when that package
   cannot build without it.

## 1. Choose the version

Releases share one number: the editor, the engine and every package that
releases, and the git tags, are all `X.Y.Z`. The editor's and engine's
`project()` versions must match the tag (`tools/ci/check_version.py`).

| The release... | Version |
|---|---|
| Only fixes things, nothing new to rely on | patch: `X.Y.Z+1` |
| Adds features, packages or public API; nothing breaks | minor: `X.Y+1.0` |
| Breaks packages or files (before 1.0) | minor, and `DEKI_OLDEST_SUPPORTED_PACKAGE` moves to it (rule 3) |

Then list what releases:

- **The editor and the engine:** always, together.
- **Each package with commits since its last tag:** check with
  `git -C packages/<id> log --oneline <last tag>..master`.
- **For each of those, its `minEngine`.** Raise it to the new version when the
  package calls engine API that is new in this release, or uses a new API of
  another package releasing with it. Otherwise leave it.

## 2. Get every branch ready

Work happens on feature branches named the same in every repo (CONTRIBUTING.md).
Before releasing:

1. **Bring master into each branch.** Fetch first; the local masters may be
   behind.

   ```bash
   git -C <repo> fetch origin
   git -C <repo> merge origin/master
   ```

   - **A CHANGELOG.md conflict:** keep master's file and put the branch's
     `## Unreleased` section above master's newest version.
   - **The `deki-engine` submodule conflict in deki-editor:** point it at the
     engine branch's own merge of master.
2. **Bring the local masters of packages that are not releasing up to date**
   (`git merge --ff-only origin/master`), so the builds below use what users
   have.
3. **The demo builds from its own copies in `deki-demo/packages/`.** Mirror
   every package into them before building it.
4. **Bring the registry checkout up to date:**
   `git -C deki-registry pull --ff-only`.

## 3. Check it

Every box, on the branches about to be released:

- [ ] **The editor builds**, and its tests pass:

  ```bash
  cmake --build build
  ctest --test-dir build --output-on-failure
  ```

- [ ] **Every releasing package's tests pass, in both byte orders:**
  `cmake --build build --target run-pkgtests-<id>`
- [ ] **Every releasing package compiles with its reflection:**
  `cmake --build build --target pkgcheck_<id>`
- [ ] **Versions and ABI agree:**

  ```bash
  python tools/ci/check_version.py
  python tools/ci/check_abi.py
  ```

- [ ] **Translations are complete for every releasing package.** Build the
  package first (the check reads its generated reflection), then for each of
  `ja`, `zh` and `ko`:

  ```bash
  python tools/ci/check_translations.py --strict --language <code> --package <path>
  ```

  Do the editor too (run with no `--package`). A new package ships
  `editor/lang/ja.json`, `zh.json` and `ko.json`.
- [ ] **The demo's firmware builds for every device it has**, and the
  [hardware checklist](hardware-checklist.md) passes on a T-Deck Plus, with
  this release's numbers added at its bottom. When a release changes frame
  timing, compare libraries and releases with the frame cap lifted:
  `targetFps` 200 in `deki-demo/settings/core.json`. At 60 the engine's
  16 ms budget caps every device at 62.5 fps. Put it back afterwards.

  Build them in `deki-demo` itself, whose build folders are warm: a device
  takes from under a minute to several minutes there, depending on what
  changed, and 10 to 15 minutes from an empty cache (0.30.3 took an hour for
  five devices in a fresh copy). A check that needs
  an empty cache, such as what a first open logs, only needs the copy opened,
  not its devices built.
- [ ] **An existing project still works.** Open a project made with the
  previous release in the new editor without updating anything, and build
  it. It must load and build as before. This is the check for rule 1.
- [ ] **A new project builds.** Run CI by hand on the branch:
  `gh workflow run CI --ref <branch>`. Its Project smoke jobs (which a push
  skips) create a project, build its code, and build it for Desktop as a
  program. Then, with the editor about to ship, do the same by hand and
  build it for one device too. Existing projects use most components; a new
  one leaves most out, and 0.30.0 went out with a Desktop build that failed
  only then.
- [ ] **An older project with an editable package upgrades and updates.** On
  a copy of a previous release's project with an editable package: open it,
  upgrade, `--packages-update all`, build. The upgrade edits an editable
  package's files, and the update must still go through.

The release workflow builds a new project from each archive before it
publishes, so a release whose new project does not build is never published.
To try that without publishing: `gh workflow run Release -f tag=<tag> -f
dry_run=true`.

Nothing goes on master until every box is ticked.

## 4. Release, in this order

`X.Y.Z` is the new version. Commits follow the house style: the subject is
the bare version, the body a few bullets, then the Co-Authored-By line if one
applies. Tags are annotated, with the version as the message:
`git tag -a X.Y.Z -m X.Y.Z`.

### 4.1 Each repo's branch onto master

For every releasing package and the demo (the Release button does deki-engine
and deki-editor itself, 4.2 and 4.3):

```bash
git -C <repo> switch master
git -C <repo> merge --ff-only <branch>
```

The branch already has master in it (step 2), so this fast-forwards.
Then push the releasing packages' master, without tags: the editor's
release workflow builds a new project with the packages' master before it
publishes (4.3), and users see nothing until the tags and the registry
(4.4, 4.5). Nothing else is pushed yet.

### 4.2 and 4.3 The engine and the editor: the Release button

**Actions → Release → Run workflow** in deki-editor, with:

- **branch:** the branch being released (the same name in every repo), or
  `master` when it is already merged;
- **version:** `X.Y.Z`;
- **publish:** unticked first.

Unticked, it is a dry run that changes nothing: it sets the version in the
engine's and editor's `CMakeLists.txt` and turns each `## Unreleased` into
`## X.Y.Z - YYYY-MM-DD` (`tools/ci/release.py stamp`), checks the versions
and the changelog, builds the Windows, Linux and macOS archives, builds a
new project and the Deki Demo with each on a clean machine (each package at
the branch of the same name where it has one, else master), and rehearses
the release commits in throwaway clones. It stops, saying why, when the
version is not above the last release or already exists, or when the branch
does not have master in it (step 2).

When it is green, run it again with **publish** ticked. After the same
checks it puts the branch onto master in deki-engine and then deki-editor
(fast-forward only), commits `X.Y.Z` with the version set in each, tags it,
points the editor's submodule at the engine's release commit, pushes, and
publishes the GitHub release **Deki Editor X.Y.Z** with the changelog
section as its notes. It stops before pushing anything if the branch moved
after it was built.

Every run, dry or not, also tries the release's credentials (the
**Publishing access** job): it asks GitHub whether the pushes would be let
through, so a green dry run means publishing will work.

#### Setting up the release app (once)

The pushes are made by a GitHub App of the organization, as the workflow's
own token can only write to deki-editor.

1. **Create it:** github.com/organizations/dekiengine/settings/apps/new.
   Any name (*Deki Release*); homepage `https://github.com/dekiengine`;
   untick **Webhook → Active**. Under **Repository permissions**, set
   **Contents** and **Workflows** to *Read and write*. **Only on this
   account**. Create.
2. **Key:** on the app's page, note its **Client ID**, then **Generate a
   private key**, which downloads a `.pem` file.
3. **Install it:** **Install App → dekiengine → Only select repositories**:
   deki-engine and deki-editor.
4. **Secrets:** in deki-editor, **Settings → Secrets and variables →
   Actions → New repository secret**: `RELEASE_APP_CLIENT_ID` (the Client
   ID) and `RELEASE_APP_KEY` (the whole `.pem` file's text). Then delete the
   `.pem` file.
5. **Rules:** in deki-editor, **Settings → Rules → Rulesets**, add the app
   to the bypass list of *Default branch changes by pull request* and of
   *Release tags by owners only* (*Always allow*). A rule added later that
   stops the release is named by the next run's Publishing access job.

**When `DEKI_OLDEST_SUPPORTED_PACKAGE` moved (rule 3), the new-project jobs
fail until the registry is pushed.** `--new-project` installs the starter's
packages from the public registry, which still lists the last release's, and
the new editor refuses every one ("this editor needs X.Y.Z or newer"). For
such a release, have the package commits and registry entries ready, do 4.4
and 4.5 while the run waits, then run the failed jobs again
(`gh run rerun <run id> --failed`). 0.40.0 went out this way.

- [ ] **Check the release** has all three archives and their `.sha256` files.

If a published release is wrong, never move its tag: fix it and release a
patch.

### 4.4 The packages

For each releasing package:

1. **`CHANGELOG.md`:** rename `## Unreleased` to `## X.Y.Z` (packages put no
   date on the heading).
2. **If `minEngine` moves:** set it in `package.json`, and add under
   `### Changed`:

   > `minEngine` X.Y.Z: built against engine X.Y.Z. A build of this package
   > from before does not load and is rebuilt.

3. Commit `X.Y.Z`, tag `X.Y.Z`, then push master and the tag.

**A new package** first needs its repository at `dekiengine/<id>`. Create it
public with a description, add it as `origin`, and push master. Its first
release is the current `X.Y.Z`.

### 4.5 The registry

The registry is what users see, and a push to its master publishes at once,
so it comes after the editor and the packages. When rule 3 applies, it comes
before the editor's release is published (4.3).

1. **For each releasing package, `deki-registry/packages/<id>.json`:**
   - append `X.Y.Z` to `versions`
   - set `latest` to it
   - copy `minEngine` and `requires` from the package's own `package.json`
2. **For a new package:** a new file with `id`, `displayName`,
   `description`, `repo`, `minEngine`, `versions`, `latest`, `requires` and
   `docs`. The `id` must match the file name.
3. Regenerate and publish the index:

   ```bash
   python build-index.py
   ```

   Commit `packages/` and `index.json` together, then push.

### 4.6 The demo

`deki-demo/deki-packages.json` and `deki-packages-lock.json`: set each
releasing package to `X.Y.Z`. Commit "Moved the demo onto X.Y.Z" and push.

### 4.7 The docs and the site

- **Reference docs:** `python tools/docs/build_docs.py --publish`
  (needs `gh`). It pushes the main docs and each package's `gh-pages`.
- **deki-web:**
  - the version in `layouts/partials/nav.html`
  - `data/registry.json`, copied from the registry's `index.json`

  Then commit and push `main`, which deploys the site.

### 4.8 Clean up

Delete the released feature branches, local and remote:

```bash
git branch -d <branch>
git push origin --delete <branch>
```

`-d` refuses a branch that is not merged, which is the check that nothing is
lost.

## 5. Right after

- [ ] **Install the release** from the GitHub release page on a clean
  machine, or with the old one moved aside. Create a project, add the
  released packages, and build for the desktop and one device.
- [ ] **Run the update path:** open a project from the previous release.
  Package Manager offers the updates; take them, build, and run.
- [ ] **Check from an editor one version back** that a releasing package with
  a raised `minEngine` is refused with "needs engine X.Y.Z or newer", not a
  compile error.

## If something is wrong

- **A package version is broken:** remove it from that package's registry
  entry (`versions`, and point `latest` back), run `build-index.py`, then
  commit and push. New installs stop at once. Fix it on master and release
  a patch. The bad tag stays; tags are never moved or deleted once pushed.
- **The editor release is broken:** release `X.Y.Z+1` with the fix. If it is
  bad enough, mark the GitHub release as a pre-release, so the update notice
  does not offer it, until the fix is out.
- **Something reached users that should not have:** say so in the next
  release's changelog, under `### Fixed`, with what to do about it.
