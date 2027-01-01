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
   fully; see 4.1 to 4.7.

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

  The Release workflow builds every ESP-IDF board's firmware too, from a new
  project with the packages about to be released (its Board firmware job),
  and does not publish until those build. It checks that the code compiles
  for each board, not that it runs there: the checklist above still does that.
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
To try that without publishing, run the Release button as a dry run (4.1 to
4.7): `gh workflow run release.yml --ref <branch> -f branch=<branch> -f
version=X.Y.Z -f publish=false`.

Nothing goes on master until every box is ticked.

## 4. Release, in this order

`X.Y.Z` is the new version. The Release button does all of it, in this
order. Its commits have the bare version as their subject, and its tags are
annotated, with the version as the message (`git tag -a X.Y.Z -m X.Y.Z`).

### 4.1 to 4.7: the Release button

**Actions → Release → Run workflow** in deki-editor, with:

- **branch:** the branch being released (the same name in every repo), or
  `master` when it is already merged;
- **version:** `X.Y.Z`;
- **publish:** unticked first.

Unticked, it is a dry run that changes nothing. It:

- sets the version in the engine's and editor's `CMakeLists.txt` and turns
  each `## Unreleased` into `## X.Y.Z - YYYY-MM-DD`
  (`tools/ci/release.py stamp`), and checks the versions and the changelog;
- builds the Windows and Linux archives (macOS is switched off for now), and
  with each, on a clean machine, a new project and the Deki Demo (each package at the branch of the
  same name where it has one, else its default branch);
- builds the docs from the Linux archive;
- rehearses every release commit in throwaway clones: the engine, the
  editor, each package, the registry, the demo and the website
  (`tools/ci/release.py publish` and `catalog`);
- asks GitHub, with the release's own credentials, whether every push would
  be let through (the **Publishing access** job).

It stops, saying why, when the version is not above the last release or
already exists, or when a branch does not have its default branch in it
(step 2). A package with changes but no `## Unreleased` in its changelog, or
with a `minEngine` above the release or below
`DEKI_OLDEST_SUPPORTED_PACKAGE`, stops it too, every one named. A green dry
run means publishing will work.

When it is green, run it again with **publish** ticked. After the same
checks it:

1. **The code (4.1 to 4.4).** In deki-engine, deki-editor (its submodule on
   the engine's release commit) and every package in the registry with
   commits since its last tag (one that only changes `.github`, its CI, does
   not count), it puts the branch onto the default branch
   (`master`, or `main` for some packages; fast-forward only). It sets the
   version: the engine's and editor's `project()`, and in each package's
   `CHANGELOG.md`, `## Unreleased` becomes `## X.Y.Z` (no date for packages).
   It commits `X.Y.Z` and tags it in each. Everything is prepared before
   anything is pushed, and it stops before pushing if the editor's branch
   moved after it was built. A package with no commits since its last tag
   keeps its version (rule 2), unless the release moves
   `DEKI_OLDEST_SUPPORTED_PACKAGE` (rule 3): then every package releases,
   one without changes with a changelog line saying so.
2. **The editor's GitHub release:** **Deki Editor X.Y.Z**, the three archives
   and their `.sha256` files, with the changelog section as its notes. When
   the release moves `DEKI_OLDEST_SUPPORTED_PACKAGE`, the registry (3) is
   pushed before this, so the new editor never finds only packages it
   refuses.
3. **The registry (4.5):** each released package's entry gets `X.Y.Z` in
   `versions` and as `latest`, with `minEngine` and `requires` from its
   `package.json`; `index.json` is made again (`build-index.py`). Users see
   the new versions from here.
4. **The demo (4.6):** its released packages move onto `X.Y.Z` in
   `deki-packages.json` and `deki-packages-lock.json`.
5. **The website (4.7):** `data/registry.json` (the registry's index),
   `data/editor_release.json` (the new release's downloads),
   `data/changelog.json` (what changed, from every `CHANGELOG.md`: the
   website's changelog page) and the version in
   `layouts/partials/structured-data.html`. The push to `main` deploys it.
6. **The docs (4.7):** built from the new registry with the Linux archive and
   published (`tools/docs/build_docs.py --publish`): the main site to
   dekiengine/docs and each package's to its `gh-pages`.

A publish that stopped half way can be run again (**Re-run failed jobs**):
what already went out is not made again.

**A new package** is not released by the button the first time: create its
repository at `dekiengine/<id>` (public, with a description), push master,
and add its registry entry by hand (`id`, `displayName`, `description`,
`repo`, `minEngine`, `versions`, `latest`, `requires`, `docs`; the `id`
must match the file name), then `python build-index.py`. From then on the
button releases it with the rest.

#### Setting up the release app (once)

The pushes are made by a GitHub App of the organization, as the workflow's
own token can only write to deki-editor.

1. **Create it:** github.com/organizations/dekiengine/settings/apps/new.
   Any name (*Deki Release*); homepage `https://github.com/dekiengine`;
   untick **Webhook → Active**. Under **Repository permissions**, set
   **Contents**, **Workflows** and **Pages** to *Read and write*. **Only on
   this account**. Create.
2. **Key:** on the app's page, note its **Client ID**, then **Generate a
   private key**, which downloads a `.pem` file.
3. **Install it:** **Install App → dekiengine → All repositories**, so a
   new package is covered too.
4. **Secrets:** in deki-editor, **Settings → Secrets and variables →
   Actions → New repository secret**: `RELEASE_APP_CLIENT_ID` (the Client
   ID) and `RELEASE_APP_KEY` (the whole `.pem` file's text). Then delete the
   `.pem` file.
5. **Rules:** add the app to the bypass list (*Always allow*) of every
   ruleset that would stop a release: in deki-editor, *Default branch
   changes by pull request* and *Release tags by owners only*; in deki-web,
   *Default branch changes by pull request*. A rule added later that stops
   the release is named by the next run's Publishing access job.

An app made before the packages were released by the button has only
Contents and Workflows and is installed on deki-engine and deki-editor:
give it **Pages** (*Read and write*; the organization owner then accepts the
new permission under **Settings → GitHub Apps → Deki Release**), and switch
its installation to **All repositories**.

**When `DEKI_OLDEST_SUPPORTED_PACKAGE` moved (rule 3), the new-project jobs
may fail until the registry is pushed.** `--new-project` installs the
starter's packages from the public registry, which still lists the last
release's, and the new editor refuses every one ("this editor needs X.Y.Z or
newer"). Then push the packages and the registry by hand with the release's
token in `RELEASE_TOKEN`
(`python tools/ci/release.py publish --version X.Y.Z --branch <branch> --push --plan plan.json`,
then `python tools/ci/release.py catalog --version X.Y.Z --plan plan.json --parts registry --push`),
and run the failed jobs again (`gh run rerun <run id> --failed`). The
publish run then goes on from there. 0.40.0 went out this way, by hand.

- [ ] **Check the release** has both archives (Windows and Linux) and their `.sha256`
  files, the registry lists the new versions, and the website offers the
  new download.

If a published release is wrong, never move its tag: fix it and release a
patch.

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
