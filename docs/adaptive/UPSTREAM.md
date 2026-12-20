# Upstream tracking and licensing

## Repository model

Proposed public repository name: `meshcore-adaptive`.

This should be a direct GitHub fork of `meshcore-dev/MeshCore`, not a fresh
repository containing copied firmware. A fork preserves upstream history,
makes rebases/merges auditable, and keeps attribution clear.

Branch model:

- `main`: latest stable upstream companion tag plus this project's patches.
- `upstream-sync/<version>`: merge/rebase work for a new upstream release.
- `feature/adaptive-tx`: controller and queue power stamping.
- `feature/canned-messages`: stock-UI quick page.
- Release tags: `adaptive-v<upstream-version>.<patch>`, for example
  `adaptive-v1.19.0.1`.

Do not track upstream `main` blindly for releases. Merge stable companion
tags, build, bench-test, then release.

## License obligations

Upstream MeshCore `license.txt` is MIT:

- use, copy, modify, merge, publish, distribute, sublicense, and sell are
  permitted;
- the upstream copyright notice and permission notice must be included in
  all copies or substantial portions;
- no warranty.

Project rules:

- Keep upstream `license.txt` intact in the fork.
- Add project copyright only for new material; do not replace upstream
  attribution.
- Check every third-party library/board file before release; PlatformIO
  dependencies retain their own licenses.
- Do not copy code from other forks without recording source, license, and
  attribution in `NOTICE`.
- Binary releases must link to the exact source tag used to build them.

## Public-repo hygiene gate

Before any public push:

1. Scan full diff and history for credentials, tokens, private keys, channel
   secrets, personal names, private hostnames, private IP addresses,
   coordinates, and local filesystem paths.
2. Verify examples use generic node/channel/preset names.
3. Verify no build artifacts, device backups, identity exports, or logs are
   tracked.
4. Build from a fresh clone.
5. Confirm repository name, description, license, and release wording with
   the project owner.

The public fork is `tim4net/meshcore-adaptive`; implementation branch `adaptive-v1.19` starts from `companion-v1.19.0`.


## Automated upstream check

`.github/workflows/upstream-sync.yml` runs weekly (Mondays 06:17 UTC)
and on manual dispatch. It:

1. fetches tags from `meshcore-dev/MeshCore` and finds the latest
   `companion-v*` tag;
2. exits quietly if the base branch (`adaptive-v1.19`) already
   contains that tag, or if an open PR/issue/sync branch for it
   already exists;
3. otherwise attempts `git merge <tag>` on a new
   `upstream-sync/<tag>` branch;
4. on a clean merge, pushes the branch and opens a PR against the
   base branch for human review — it never merges to the base branch
   itself and never force-pushes;
5. on conflict, aborts the merge, pushes nothing, and opens an issue
   listing the conflicted files for a human to sync manually.

Only the built-in `GITHUB_TOKEN` is used (contents/pull-requests/
issues write). No other secrets, credentials, or personal data are
involved. A human must review every sync PR, confirm CI (unit tests
plus Heltec V4 companion builds via `pr-build-check.yml`), and
bench-test before any release.
