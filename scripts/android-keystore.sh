#!/usr/bin/env bash
# Makes the key the Android app's releases are signed with, once, and puts it into the
# GitHub repository's secrets (with gh, if it is there and you say yes).
#
# Android updates an installed app only from a package signed with the same key: keep the
# file and its password somewhere safe. Without them, a new version can only be installed
# after removing the old one, with its library.
set -euo pipefail

file="${1:-$HOME/.config/ournotes-release/android.keystore}"
alias=ournotes
if [ -f "$file" ]; then
    echo "$file is there already."
    read -rsp "Its password: " password; echo
else
    mkdir -p "$(dirname "$file")" && chmod 700 "$(dirname "$file")"
    read -rsp "A password for the key (6 characters or more): " password; echo
    read -rsp "Again: " again; echo
    [ "$password" = "$again" ] || { echo "They differ." >&2; exit 1; }
    PASSWORD="$password" keytool -genkeypair -keystore "$file" -storetype PKCS12 -alias "$alias" -keyalg RSA \
        -keysize 4096 -validity 20000 -dname "CN=OurNotes" -storepass:env PASSWORD -keypass:env PASSWORD
    chmod 600 "$file"
fi
PASSWORD="$password" keytool -list -keystore "$file" -alias "$alias" -storepass:env PASSWORD | tail -n1

if command -v gh >/dev/null; then
    read -rp "Put it into this repository's GitHub secrets (ANDROID_KEYSTORE, ANDROID_KEYSTORE_PASSWORD)? [y/N] " yes
    if [ "$yes" = y ] || [ "$yes" = Y ]; then
        base64 < "$file" | tr -d '\n' | gh secret set ANDROID_KEYSTORE
        printf %s "$password" | gh secret set ANDROID_KEYSTORE_PASSWORD
    fi
fi
echo "The key: $file"
