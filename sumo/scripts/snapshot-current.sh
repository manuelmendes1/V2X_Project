#!/usr/bin/env bash
set -eu

SUMO_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
CURRENT="$SUMO_ROOT/current"
VERSIONS="$SUMO_ROOT/versions"
LABEL="${1:-pre-change}"

if ! [[ "$LABEL" =~ ^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$ ]]; then
    echo "ERROR: rótulo inválido: $LABEL" >&2
    exit 2
fi

if [[ ! -d "$CURRENT" || ! -d "$VERSIONS" ]]; then
    echo "ERROR: estrutura current/versions incompleta" >&2
    exit 3
fi

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
DEST="$VERSIONS/${STAMP}-${LABEL}"

if [[ -e "$DEST" || -L "$DEST" ]]; then
    echo "ERROR: snapshot já existe; não será sobrescrito: $DEST" >&2
    exit 4
fi

mkdir -p "$DEST/current"
cp -a "$CURRENT/." "$DEST/current/"

(
    cd "$DEST/current"
    find . -type f -print0 |
        sort -z |
        xargs -0 -r sha256sum
) > "$DEST/SHA256SUMS"

cat > "$DEST/README.md" <<EOF_INNER
# Snapshot SUMO

- ID: ${STAMP}-${LABEL}
- Data UTC: $(date -u --iso-8601=seconds)
- Origem: current/
- Manifesto de integridade: SHA256SUMS

Snapshot histórico pré-alteração. Não editar nem reutilizar este diretório.
EOF_INNER

(
    cd "$DEST/current"
    sha256sum -c ../SHA256SUMS
)

printf '%s\n' "complete" > "$DEST/SNAPSHOT_COMPLETE"

# Proteção contra alterações acidentais no histórico.
chmod -R a-w "$DEST"

printf 'SNAPSHOT_CREATED=%s\n' "$DEST"
printf 'SNAPSHOT_FILES=%s\n' \
    "$(find "$DEST/current" -type f | wc -l | tr -d ' ')"
echo "SNAPSHOT_SHA256=PASS"
