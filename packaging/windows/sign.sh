#!/usr/bin/env bash
# Optional Authenticode signing hook for Windows package files and installer.
# Does nothing when WINDOWS_SIGN_CERT_PFX is unset. Set WINDOWS_SIGN_CERT_PFX
# and WINDOWS_SIGN_CERT_PASSWORD (and optionally SIGNTOOL or
# WINDOWS_SIGN_TIMESTAMP_URL) to sign in CI or locally.
set -euo pipefail

if [ -z "${WINDOWS_SIGN_CERT_PFX:-}" ]; then
    exit 0
fi
if [ ! -f "$WINDOWS_SIGN_CERT_PFX" ]; then
    echo "Signing certificate not found: $WINDOWS_SIGN_CERT_PFX" >&2
    exit 1
fi

native_path() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -w "$1"
    else
        printf '%s' "$1"
    fi
}

SIGNTOOL="${SIGNTOOL:-}"
if [ -n "$SIGNTOOL" ] && command -v cygpath >/dev/null 2>&1; then
    SIGNTOOL="$(cygpath -u "$SIGNTOOL")"
fi
if [ -z "$SIGNTOOL" ] || [ ! -x "$SIGNTOOL" ]; then
    SIGNTOOL="$(command -v signtool.exe 2>/dev/null || command -v signtool 2>/dev/null || true)"
fi
if { [ -z "$SIGNTOOL" ] || [ ! -x "$SIGNTOOL" ]; } && command -v cygpath >/dev/null 2>&1; then
    while IFS= read -r candidate; do
        if [ -n "$candidate" ] && [ -x "$candidate" ]; then
            SIGNTOOL="$candidate"
            break
        fi
    done < <(ls -d "/c/Program Files (x86)/Windows Kits/10/bin"/*/x64/signtool.exe \
                  "/c/Program Files/Windows Kits/10/bin"/*/x64/signtool.exe 2>/dev/null | sort -Vr)
fi
if [ -z "$SIGNTOOL" ] || [ ! -x "$SIGNTOOL" ]; then
    echo "signtool.exe not found; cannot sign Windows packages" >&2
    exit 1
fi

CERT="$(native_path "$WINDOWS_SIGN_CERT_PFX")"
PASSWORD="${WINDOWS_SIGN_CERT_PASSWORD:-}"
TIMESTAMP="${WINDOWS_SIGN_TIMESTAMP_URL:-http://timestamp.digicert.com}"
for file in "$@"; do
    [ -f "$file" ] || { echo "Signing target not found: $file" >&2; exit 1; }
    "$SIGNTOOL" sign /fd SHA256 /td SHA256 /tr "$TIMESTAMP" \
        /f "$CERT" /p "$PASSWORD" "$(native_path "$file")"
    "$SIGNTOOL" verify /pa "$(native_path "$file")"
done
