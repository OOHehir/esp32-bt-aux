#!/usr/bin/env bash
# write the credentials in wifi.yaml to a board over USB, via provision_nvs.sh.
#
#   ./tools/provision_wifi.sh -p /dev/ttyUSB0 [-f wifi.yaml]
set -euo pipefail
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
file="$repo_root/wifi.yaml"
args=()
while [[ $# -gt 0 ]]; do
    case "$1" in
        -f) file="$2"; shift 2 ;;
        *)  args+=("$1"); shift ;;
    esac
done
[[ -f "$file" ]] || { echo "$file not found: copy wifi.example.yaml to it and fill it in" >&2; exit 1; }

# reads only the flat, single-quoted form wifi.example.yaml shows, so no YAML
# library is needed.
field() {
    python3 -I - "$file" "$1" <<'PY'
import re, sys
text = open(sys.argv[1]).read()
m = re.search(r"^%s:\s*'((?:[^']|'')*)'\s*$" % re.escape(sys.argv[2]), text, re.M)
if not m:
    sys.exit(f"{sys.argv[1]}: no single-quoted '{sys.argv[2]}:' line")
print(m.group(1).replace("''", "'"))
PY
}
ssid="$(field ssid)"
APP_WIFI_PASS="$(field password)" exec "$repo_root/tools/provision_nvs.sh" "${args[@]}" -s "$ssid"
