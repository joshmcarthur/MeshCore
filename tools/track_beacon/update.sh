#!/usr/bin/env bash
# Moves the current branch from the MeshCore release it is based on to the newest one.
# Changes nothing on any remote. Exit codes: 0 = done or already up to date, 2 = conflicts (rebase undone)
set -euo pipefail

UPSTREAM=${UPSTREAM:-https://github.com/meshcore-dev/MeshCore.git}

output() { echo "$1=$2"; if [ -n "${GITHUB_OUTPUT:-}" ]; then echo "$1=$2" >> "$GITHUB_OUTPUT"; fi; }

main() {      # a function, so that it is all read before the rebase replaces this file
  cd "$(git rev-parse --show-toplevel)"
  git fetch --quiet --force "$UPSTREAM" 'refs/tags/companion-v*:refs/tags/companion-v*'

  local base latest
  base=$(git describe --tags --abbrev=0 --match 'companion-v[0-9]*' HEAD)
  # full releases only, no -rc or -beta
  latest=$(git tag --list 'companion-v*' | grep -E '^companion-v[0-9]+\.[0-9]+\.[0-9]+$' | sort -V | tail -1)
  output base "$base"
  output latest "$latest"
  output old_sha "$(git rev-parse HEAD)"

  if [ "$(printf '%s\n' "$base" "$latest" | sort -V | tail -1)" = "$base" ]; then
    output changed false
    return 0
  fi

  if ! git rebase --onto "$latest" "$base"; then
    echo "Conflicts in:"
    git diff --name-only --diff-filter=U | tee conflicts.txt
    git rebase --abort
    output changed false
    return 2
  fi
  output changed true
}

main "$@"; exit
