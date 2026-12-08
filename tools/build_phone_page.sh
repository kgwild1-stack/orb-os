#!/usr/bin/env bash
# Puts the phone app into the firmware: gzips web/phone/index.html into src/phone_page_data.h
# and embeds web/phone/icon.png as src/phone_icon_data.h. Run after editing either, then
# rebuild. Part of this fork (OUR-NOTES.md); see src/phone_page.h.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
[ -f web/phone/icon.png ] || python3 tools/make_phone_icon.py web/phone/icon.png
# Refuse a page whose script does not parse: on the Orb that is a blank screen with no error
# anyone can see (2026-12-01). macOS's own JavaScript engine does the check; no Node needed.
python3 -I -c 'import re,sys; h=open(sys.argv[1]).read(); open(sys.argv[2],"w").write(re.search(r"<script>(.*)</script>", h, re.S).group(1))' \
    web/phone/index.html "$tmp/page.js"
if ! command -v osascript >/dev/null; then
    # Not on a Mac (the cloud session): Node does the same parse check.
    node --check "$tmp/page.js" 2>"$tmp/js.err" || { echo "web/phone/index.html: the script does not parse, not embedding it:" >&2; cat "$tmp/js.err" >&2; exit 1; }
elif ! osascript -l JavaScript -e 'function run(a){ const s = $.NSString.stringWithContentsOfFileEncodingError(a[0], $.NSUTF8StringEncoding, null).js; new Function(s); return "ok"; }' "$tmp/page.js" >/dev/null 2>"$tmp/js.err"; then
    echo "web/phone/index.html: the script does not parse, not embedding it:" >&2
    cat "$tmp/js.err" >&2
    exit 1
fi
# The page's version is a hash of its own text, stamped into the copy the Orb serves and into
# the firmware. /api/state reports the firmware's, and a phone running an older copy reloads
# itself: a Home Screen app otherwise keeps running whatever it first loaded (2026-12-01).
ver="$( (command -v shasum >/dev/null && shasum web/phone/index.html || sha1sum web/phone/index.html) | cut -c1-10)"
sed "s/__PAGE_VERSION__/$ver/" web/phone/index.html > "$tmp/index.html"
grep -q "\"$ver\"" "$tmp/index.html" || { echo "web/phone/index.html has no __PAGE_VERSION__ to stamp" >&2; exit 1; }
gzip -9 -n -c "$tmp/index.html" > "$tmp/page.gz"
python3 tools/embed_bytes.py "$tmp/page.gz" src/phone_page_data.h PHONE_PAGE
printf '\nstatic const char PHONE_PAGE_VERSION[] = "%s";\n' "$ver" >> src/phone_page_data.h
python3 tools/embed_bytes.py web/phone/icon.png src/phone_icon_data.h PHONE_ICON
echo "page $ver: $(wc -c < web/phone/index.html) bytes, $(wc -c < "$tmp/page.gz") gzipped"
