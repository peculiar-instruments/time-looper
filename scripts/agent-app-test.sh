#!/usr/bin/env bash
# Test whether a GitHub App's approving review satisfies branch protection's
# required approval on thegdyne/time-looper. Re-runnable; cleans up after itself.
#
#   scripts/agent-app-test.sh [ORG]        ORG defaults to peculiar-instruments
#                                          (use ORG=- to create the App on your personal account)
# Needs: gh (logged in as thegdyne), git, openssl, python3, curl. macOS bash 3.2 is fine.
# Web clicks (the only ones): create the org first, then this script opens two pages:
# "Create GitHub App" (1 click) and "Install" (1 click).
set -euo pipefail

REPO="thegdyne/time-looper"
ORG="${1:-peculiar-instruments}"
APP_NAME="${APP_NAME:-peculiar-claude-agent}"
CFG="$HOME/.config/time-looper-agent-app"
PORT=8765
mkdir -p "$CFG"; chmod 700 "$CFG"

b64url() { openssl base64 -A | tr '+/' '-_' | tr -d '='; }

make_jwt() {
  local now iat exp hdr pay sig
  now=$(date +%s); iat=$((now-60)); exp=$((now+540))
  hdr=$(printf '{"alg":"RS256","typ":"JWT"}' | b64url)
  pay=$(printf '{"iat":%s,"exp":%s,"iss":"%s"}' "$iat" "$exp" "$APP_ID" | b64url)
  sig=$(printf '%s.%s' "$hdr" "$pay" | openssl dgst -sha256 -sign "$CFG/app.pem" | b64url)
  printf '%s.%s.%s' "$hdr" "$pay" "$sig"
}

app_api() { # METHOD PATH [curl args]  (authenticates as the App itself)
  local m="$1" p="$2"; shift 2
  curl -sS -X "$m" -H "Authorization: Bearer $(make_jwt)" -H "Accept: application/vnd.github+json" "https://api.github.com$p" "$@"
}

# ---- 1. Create the App (manifest flow, one click) --------------------------------
if [ ! -f "$CFG/app.json" ]; then
  echo "== Creating GitHub App '$APP_NAME' (one click in the browser)"
  if [ "$ORG" = "-" ]; then TARGET="https://github.com/settings/apps/new"
  else TARGET="https://github.com/organizations/$ORG/settings/apps/new"; fi
  export TARGET PORT APP_NAME CFG
  python3 - <<'PY'
import http.server, json, os, urllib.parse, urllib.request, webbrowser, html
port=int(os.environ["PORT"]); cfg=os.environ["CFG"]
manifest={"name":os.environ["APP_NAME"],"url":"https://github.com/thegdyne/time-looper",
 "redirect_url":f"http://localhost:{port}/cb","public":False,
 "hook_attributes":{"url":"https://example.com/unused","active":False},
 "default_permissions":{"pull_requests":"write","contents":"write","issues":"write"},"default_events":[]}
page=f'''<form id=f method=post action="{os.environ["TARGET"]}"><input type=hidden name=manifest value="{html.escape(json.dumps(manifest))}">
<p>Click the button, then "Create GitHub App" on GitHub.</p><button>Continue to GitHub</button></form>'''
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self,*a): pass
    def do_GET(self):
        u=urllib.parse.urlparse(self.path)
        if u.path=="/cb":
            code=urllib.parse.parse_qs(u.query)["code"][0]
            req=urllib.request.Request(f"https://api.github.com/app-manifests/{code}/conversions",method="POST",headers={"Accept":"application/vnd.github+json"})
            d=json.load(urllib.request.urlopen(req))
            open(cfg+"/app.pem","w").write(d["pem"]); os.chmod(cfg+"/app.pem",0o600)
            json.dump({"id":d["id"],"slug":d["slug"]},open(cfg+"/app.json","w"))
            self.send_response(200); self.end_headers(); self.wfile.write(b"App created. You can close this tab.")
            self.server.done=True
        else:
            self.send_response(200); self.send_header("Content-Type","text/html"); self.end_headers(); self.wfile.write(page.encode())
s=http.server.HTTPServer(("127.0.0.1",port),H); s.done=False
webbrowser.open(f"http://localhost:{port}/")
while not s.done: s.handle_request()
PY
fi
APP_ID=$(python3 -c "import json;print(json.load(open('$CFG/app.json'))['id'])")
SLUG=$(python3 -c "import json;print(json.load(open('$CFG/app.json'))['slug'])")

# ---- 2. Install it on the repo (one click) ---------------------------------------
get_inst() { app_api GET "/repos/$REPO/installation" -o "$CFG/inst.json" -w '%{http_code}'; }
if [ "$(get_inst)" != "200" ]; then
  echo "== Install the App on $REPO (one click): choose 'Only select repositories' > time-looper > Install"
  open "https://github.com/apps/$SLUG/installations/new" 2>/dev/null || echo "Open: https://github.com/apps/$SLUG/installations/new"
  until [ "$(get_inst)" = "200" ]; do sleep 3; done
fi
INST=$(python3 -c "import json;print(json.load(open('$CFG/inst.json'))['id'])")
TOKEN=$(app_api POST "/app/installations/$INST/access_tokens" | python3 -c "import json,sys;print(json.load(sys.stdin)['token'])")
echo "== Got a short-lived App token (expires in 1 hour)"

# ---- 3. Throwaway docs PR as you, approve as the App -----------------------------
BR="tmp/app-approval-test-$(date +%s)"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
gh repo clone "$REPO" "$TMP/r" -- --depth 1 -q
( cd "$TMP/r"
  git checkout -q -b "$BR"
  mkdir -p docs/tmp && echo "App approval test $(date -u +%FT%TZ). Safe to delete." > docs/tmp/app-approval-test.md
  git add -A; git commit -q -m "Docs: throwaway App approval test"; git push -q origin "$BR" )
PR=$(gh api "repos/$REPO/pulls" -f title="TEMP: App approval test (will be closed)" -f head="$BR" -f base=main -f body="Throwaway. Closed by scripts/agent-app-test.sh." --jq .number)
echo "== Opened throwaway PR #$PR; waiting for checks (docs-only: macOS job is skipped)"
state() { gh api "repos/$REPO/pulls/$PR" --jq .mergeable_state; }
for i in $(seq 1 40); do S=$(state); [ "$S" != "unknown" ] && [ "$S" != "null" ] && [ "$S" != "" ] && [ "$i" -ge 6 ] && break; sleep 6; done
BEFORE=$(state)
echo "   before approval: mergeable_state=$BEFORE (expected: blocked)"

curl -sS -X POST -H "Authorization: Bearer $TOKEN" -H "Accept: application/vnd.github+json" \
  "https://api.github.com/repos/$REPO/pulls/$PR/reviews" -d '{"event":"APPROVE","body":"App approval test."}' \
  | python3 -c "import json,sys;d=json.load(sys.stdin);print('   App review posted:',d.get('state',d.get('message')))"
sleep 8
AFTER=$(state)
echo "   after App approval: mergeable_state=$AFTER"

echo
case "$AFTER" in
  clean|unstable|has_hooks) echo "RESULT: YES. The App's approval satisfies branch protection. GitHub Apps are viable agent identities." ;;
  blocked) echo "RESULT: NO. Still blocked after the App approved. Use machine-user accounts instead." ;;
  *) echo "RESULT: INCONCLUSIVE ($AFTER). Re-run, or check PR #$PR by hand before it is closed." ;;
esac

# ---- 4. Clean up -----------------------------------------------------------------
gh api -X PATCH "repos/$REPO/pulls/$PR" -f state=closed >/dev/null
gh api -X DELETE "repos/$REPO/git/refs/heads/$BR" >/dev/null || true
echo "== Cleaned up: PR #$PR closed, branch deleted. App credentials kept in $CFG (delete that folder to reset)."
