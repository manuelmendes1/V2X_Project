#!/usr/bin/env bash
set -euo pipefail

ROOT="$(git rev-parse --show-toplevel 2>/dev/null)" || {
  echo "ERROR: execute a partir de um checkout Git do repositório." >&2
  exit 2
}
BRANCH="${1:-$(git -C "$ROOT" branch --show-current)}"

if [[ "$BRANCH" =~ ^fix/(c-[0-9]+)- ]]; then
  PROBLEM_ID="${BASH_REMATCH[1]^^}"
  PROFILE="$ROOT/scripts/problem-tests/${PROBLEM_ID}.sh"
  if [[ -f "$PROFILE" && -x "$PROFILE" ]]; then
    echo "PROBLEM_ID=$PROBLEM_ID"
    echo "PROBLEM_BRANCH=$BRANCH"
    exec "$PROFILE"
  fi
fi

cd "$ROOT"
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=scratch python3 -m unittest discover -s scratch/v2x_analyzer/tests -p 'test_*.py' -v

if [[ ! -x "$ROOT/ns3" ]]; then
  echo "Overlay checkout: full V2X suite runs in the self-hosted full-v2x job with an ns-3.47 workspace."
  exit 0
fi

PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --suite all
