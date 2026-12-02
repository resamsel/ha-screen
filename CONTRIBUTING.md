# Contributing

Building, flashing and testing are described in [docs/development.md](docs/development.md); the
code's structure in [ARCHITECTURE.md](ARCHITECTURE.md).

## Branches and pull requests

- Work on a branch off `main` and open a pull request; `main` is never pushed to directly.
- Commit messages follow [Conventional Commits](https://www.conventionalcommits.org/):
  `feat: …`, `fix: …`, `docs: …`, `ci: …`. A pull request that resolves an issue says
  `Closes #<issue>` in its description.
- Keep the commits of a pull request as they are: one change per commit, no squashing.

## Rebase, never merge

`main` has a linear history (the branch rules require it), and pull requests are merged with
**Rebase and merge** only.

- To bring a branch up to date with `main`, or to resolve conflicts with it, rebase it:

  ```bash
  git fetch origin
  git rebase origin/main
  git push --force-with-lease
  ```

- Never merge `main` into a branch: a merge commit on the branch makes GitHub refuse
  *Rebase and merge* ("This branch can't be rebased").
- Force-push only your own pull-request branches (`--force-with-lease`), never `main`.

## Before you open a pull request

- The host tests pass (`test/run.sh`, see [docs/development.md](docs/development.md)).
- Every board still builds: CI builds each board's firmware on every pull request.
- Changes to the display or touch are checked on a real board where possible; say in the
  pull request what was tested on hardware and what wasn't.
