#!/usr/bin/env bash
set -euo pipefail

(cd dist && sha256sum --check --strict SHA256SUMS)
assets=(dist/redoctane-95025-usb.bin dist/redoctane-95025-ota.bin dist/SHA256SUMS)

repo="repos/$GITHUB_REPOSITORY"
marker="<!-- firmware-run: $GITHUB_RUN_ID -->"
releases=$(gh api --paginate --slurp "$repo/releases?per_page=100")
previous=$(jq -c --arg marker "$marker" 'first(.[][] | select((.body // "") | contains($marker))) // empty' <<< "$releases")

if [[ -n "$previous" ]]; then
  tag=$(jq -r '.tag_name' <<< "$previous")
  if [[ $(jq -r '.draft' <<< "$previous") == false ]]; then
    echo "Release $tag is already published."
    exit 0
  fi
  gh release upload "$tag" "${assets[@]}" --clobber
else
  # Use the original trigger time so reruns spanning a month boundary stay in the same month.
  created_at=$(gh api "$repo/actions/runs/$GITHUB_RUN_ID" --jq '.created_at')
  month=$(TZ=America/Edmonton date --date="$created_at" +%Y.%m)
  # Drafts reserve versions too, and a tag can exist without a release.
  release_tags=$(jq -r '.[][] | .tag_name' <<< "$releases")
  git_tags=$(gh api --paginate "$repo/git/matching-refs/tags/$month." --jq '.[].ref | ltrimstr("refs/tags/")')
  tag=$(printf '%s\n' "$release_tags" "$git_tags" | awk -F. -v month="$month" '
    BEGIN { max = -1 }
    NF == 3 && $1 "." $2 == month && $3 ~ /^[0-9][0-9]+$/ {
      if ($3 + 0 > max) max = $3 + 0
    }
    END { printf "%s.%02d\n", month, max + 1 }
  ')

  notes="$RUNNER_TEMP/release-notes.md"
  cat > "$notes" <<'EOF'
### Firmware downloads

- **USB installation** — flash `redoctane-95025-usb.bin` at `0x0000` using [ESPHome Web](https://web.esphome.io/) or esptool.
- **Wi-Fi update** — upload `redoctane-95025-ota.bin` through the guitar’s update page.
- **SHA-256 checksums** — verify both images with `SHA256SUMS`.
EOF
  repo_url="$GITHUB_SERVER_URL/$GITHUB_REPOSITORY"
  printf '\n[Source commit](%s/commit/%s) · [GitHub Actions build](%s/actions/runs/%s)\n\n%s\n' \
    "$repo_url" "$GITHUB_SHA" "$repo_url" "$GITHUB_RUN_ID" "$marker" >> "$notes"

  gh release create "$tag" "${assets[@]}" --draft --target "$GITHUB_SHA" \
    --title "RedOctane 95025 firmware $tag" --notes-file "$notes"
fi

main_sha=$(gh api "$repo/git/ref/heads/main" --jq '.object.sha')
latest=false
if [[ "$main_sha" == "$GITHUB_SHA" ]]; then
  latest=true
fi
gh release edit "$tag" --draft=false --latest="$latest"
