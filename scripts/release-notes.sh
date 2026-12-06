#!/usr/bin/env bash
# Usage: bash scripts/release-notes.sh vMAJOR.MINOR.PATCH FIRMWARE_UF2 REPO_URL
set -euo pipefail
cd "$(dirname "$0")/.."

tag=$1
firmware=$2
repo_url=$3
docs_url="$repo_url/blob/$tag"
previous=$(git describe --tags --abbrev=0 --match 'v[0-9]*.[0-9]*.[0-9]*' "$tag^" 2>/dev/null || true)
range=${previous:+$previous..}$tag

section() {
    local title=$1 pattern=$2 lines
    lines=$(git log --no-merges --format='%s%x09%h' "$range" | grep -E "$pattern" |
        grep -vE '^chore(\([^)]*\))?: bump version' |
        awk -F '\t' -v url="$repo_url" '{ printf "- %s ([%s](%s/commit/%s))\n", $1, $2, url, $2 }' || true)
    [[ -n $lines ]] && printf '### %s\n\n%s\n\n' "$title" "$lines"
    return 0
}

printf 'Download `%s` and follow the [installation instructions](%s/README.md#installation).\n\n' "${firmware##*/}" "$docs_url"
printf '### SHA-256\n\n```text\n'
(cd "$(dirname "$firmware")" && sha256sum "${firmware##*/}")
printf '```\n\n'

section Features '^feat(\(|!|:)'
section 'Fixes and performance' '^(fix|perf)(\(|!|:)'
section 'Other changes' '^(refactor|docs|build|ci|test|style|chore|revert)(\(|!|:)'

if [[ -n $previous ]]; then
    printf '**Full changelog**: %s/compare/%s...%s\n\n' "$repo_url" "$previous" "$tag"
fi
printf 'Third-party firmware notices: [THIRD_PARTY_NOTICES.md](%s/THIRD_PARTY_NOTICES.md)\n' "$docs_url"
