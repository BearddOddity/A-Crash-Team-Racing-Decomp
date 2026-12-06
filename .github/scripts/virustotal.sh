#!/usr/bin/env bash
# Sends files to VirusTotal, waits for its antivirus engines' verdict and writes a Markdown block for release notes:
# each file, how many engines flagged it, and a link to its full report, between <!-- virustotal --> markers (an
# earlier block is replaced by .github/workflows/virustotal.yml). Used by the virustotal and release workflows.
#
#     VT_API_KEY=... .github/scripts/virustotal.sh OUT.md FILE...
#
# A file VirusTotal analysed in the last 7 days (the release workflow's scan, then the publish's) takes that report
# instead of a new upload: VirusTotal answers 409 to the same file sent again while it is still being analysed.
# Files over 32 MB go through VirusTotal's one-time upload URL (up to 650 MB). The free API allows 4 requests a
# minute, so it asks for each verdict every 30 s, for up to 45 minutes. A file some engine flags gets a warning
# annotation. Exits 0 when no engine flagged anything, 3 when one did (the block is written either way).
set -euo pipefail
out="$1"; shift
VT="${VT:-https://www.virustotal.com/api/v3}"
: "${VT_API_KEY:?VT_API_KEY is not set}"

vt() { curl -sS --fail-with-body --retry 3 --retry-all-errors -H "x-apikey: $VT_API_KEY" "$@"; }
# The file's report, when VirusTotal has one with a finished analysis: its age in seconds, then its stats.
report() {
  curl -sS --fail -H "x-apikey: $VT_API_KEY" "$VT/files/$1" > report.json 2>/dev/null || return 1
  jq -e '.data.attributes.last_analysis_date' report.json > /dev/null || return 1
  jq -r '(now - .data.attributes.last_analysis_date | floor), (.data.attributes.last_analysis_stats | tojson)' report.json
}
{
  echo "<!-- virustotal -->"
  echo "### VirusTotal"
  echo
  echo "| File | Engines that flagged it | Report |"
  echo "|---|---|---|"
} > "$out"
flagged=0
for f in "$@"; do
  name=$(basename "$f")
  sha=$(sha256sum "$f" | cut -d' ' -f1)
  stats=""
  status=queued
  if known=$(report "$sha") && [ "$(head -1 <<<"$known")" -lt 604800 ]; then
    echo "$name: sha256 $sha, analysed by VirusTotal $(( $(head -1 <<<"$known") / 60 )) min ago: that report"
    stats=$(tail -1 <<<"$known")
    status=completed
  else
    if [ "$(stat -c %s "$f")" -gt 32000000 ]; then
      url=$(vt "$VT/files/upload_url" | jq -r .data)
    else
      url="$VT/files"
    fi
    code=$(curl -sS -o upload.json -w '%{http_code}' --retry 3 -H "x-apikey: $VT_API_KEY" -F "file=@$f" "$url")
    if [ "$code" = 200 ]; then
      analysis=$(jq -r .data.id upload.json)
      echo "$name: sha256 $sha, analysis $analysis"
      for i in $(seq 1 90); do
        sleep "${VT_WAIT:-30}"
        vt "$VT/analyses/$analysis" > analysis.json
        status=$(jq -r .data.attributes.status analysis.json)
        echo "  $(date -u +%H:%M:%S) $status"
        [ "$status" = completed ] && break
      done
      stats=$(jq -c '.data.attributes.stats' analysis.json)
    elif [ "$code" = 409 ]; then
      # Sent a moment ago by another run and still being analysed: wait for its report.
      echo "$name: sha256 $sha, already being analysed: waiting for its report"
      for i in $(seq 1 90); do
        sleep "${VT_WAIT:-30}"
        if known=$(report "$sha"); then stats=$(tail -1 <<<"$known"); status=completed; break; fi
        echo "  $(date -u +%H:%M:%S) not yet"
      done
    else
      echo "::error::VirusTotal answered $code to the upload of $name: $(head -c 400 upload.json)"
      exit 1
    fi
  fi
  [ -n "$stats" ] || stats='{}'
  read -r bad total < <(jq -r '"\((.malicious // 0) + (.suspicious // 0)) \((.malicious // 0) + (.suspicious // 0) + (.undetected // 0) + (.harmless // 0))"' <<<"$stats")
  if [ "$status" = completed ]; then verdict="$bad of $total"; else verdict="still scanning ($bad of $total so far)"; fi
  if [ "$bad" -gt 0 ]; then
    flagged=1
    echo "::warning::$name: $bad of $total engines flagged it. Read the report before trusting it."
  fi
  echo "| \`$name\` | $verdict | [report](https://www.virustotal.com/gui/file/$sha) |" >> "$out"
done
{
  echo
  echo "Scanned $(date -u '+%Y-%m-%d %H:%M UTC') by the [${GITHUB_WORKFLOW:-virustotal} workflow](${GITHUB_SERVER_URL:-https://github.com}/${GITHUB_REPOSITORY:-}/actions/runs/${GITHUB_RUN_ID:-})."
  echo "<!-- /virustotal -->"
} >> "$out"
[ "$flagged" = 0 ] || exit 3
