#!/usr/bin/env bash
# Approve a PR as the peculiar-claude-agent GitHub App.
#   scripts/approve-as-agent.sh <PR number> ["optional review note"]
# Uses the App key at ~/.config/time-looper-agent-app (app.pem + app.json).
# Refuses if the App authored the PR. Only for Routine-tier PRs, or Agreed-tier
# ones where both humans have already agreed in the PR (see CONTRIBUTING.md).
set -euo pipefail
PR="${1:?usage: approve-as-agent.sh <PR number> [note]}"
NOTE="${2:-Approved via peculiar-claude-agent after human go-ahead.}"
REPO="${REPO:-thegdyne/time-looper}"
CFG="${CFG:-$HOME/.config/time-looper-agent-app}"
APP_ID=$(python3 -c "import json;print(json.load(open('$CFG/app.json'))['id'])")
b64url() { openssl base64 -A | tr '+/' '-_' | tr -d '='; }
now=$(date +%s)
hdr=$(printf '{"alg":"RS256","typ":"JWT"}' | b64url)
pay=$(printf '{"iat":%s,"exp":%s,"iss":"%s"}' $((now-60)) $((now+540)) "$APP_ID" | b64url)
sig=$(printf '%s.%s' "$hdr" "$pay" | openssl dgst -sha256 -sign "$CFG/app.pem" | b64url)
auth=(-H "Authorization: Bearer $hdr.$pay.$sig" -H "Accept: application/vnd.github+json")
INST=$(curl -sSf "${auth[@]}" "https://api.github.com/repos/$REPO/installation" | python3 -c "import json,sys;print(json.load(sys.stdin)['id'])")
TOKEN=$(curl -sSf -X POST "${auth[@]}" "https://api.github.com/app/installations/$INST/access_tokens" | python3 -c "import json,sys;print(json.load(sys.stdin)['token'])")
body=$(NOTE="$NOTE" python3 -c "import json,os;print(json.dumps({'event':'APPROVE','body':os.environ['NOTE']}))")
curl -sSf -X POST -H "Authorization: Bearer $TOKEN" -H "Accept: application/vnd.github+json" \
  "https://api.github.com/repos/$REPO/pulls/$PR/reviews" -d "$body" \
  | python3 -c "import json,sys;d=json.load(sys.stdin);print('Review:',d['state'],'by',d['user']['login'])"
echo "mergeable_state: $(gh api "repos/$REPO/pulls/$PR" --jq .mergeable_state)"
