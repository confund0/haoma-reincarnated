#!/bin/sh
# Builds the signed apks of $TAG from the HEAD of this tree, in a fresh
# Alpine container. Needs TAG, ALPINE and ABUILD_KEY; the packages go to
# out/.
set -eu

ver=${TAG#v}
pkgver=$(printf '%s' "$ver" | tr - _)
grep -qx "pkgver=$pkgver" packaging/alpine/APKBUILD || { echo "FATAL: APKBUILD pkgver is not $pkgver" >&2; exit 1; }

apk update
apk add abuild build-base git openssl

# abuild runs as a normal user, as on Alpine's builders: root ignores
# file modes, so a build as root tests less. The group abuild lets
# abuild -r install the build dependencies (abuild-sudo).
adduser -D builder
addgroup builder abuild
home=/home/builder

key=$home/haoma.rsa
printf '%s\n' "$ABUILD_KEY" > "$key"
chmod 600 "$key"
openssl rsa -in "$key" -pubout 2>/dev/null | cmp -s - keys/haoma.rsa.pub || { echo "FATAL: ABUILD_KEY does not match keys/haoma.rsa.pub" >&2; exit 1; }
cp keys/haoma.rsa.pub /etc/apk/keys/
cp keys/haoma.rsa.pub "$key.pub"

work=$home/abuild
mkdir -p "$work/pkg" "$work/distfiles" "$work/repo"
git config --global --add safe.directory "$PWD"
git archive --prefix="haoma-reincarnated-$ver/" -o "$work/distfiles/haoma-$pkgver.tar.gz" HEAD
cp packaging/alpine/APKBUILD packaging/alpine/*.post-install "$work/pkg/"
chown -R builder:builder "$key" "$key.pub" "$work"

# su without -l keeps these variables.
export SRCDEST="$work/distfiles" REPODEST="$work/repo" PACKAGER_PRIVKEY="$key"
export PACKAGER="confundo <confundo@tutanota.com>"
su builder -c "cd $work/pkg && abuild checksum && abuild -r"

mkdir -p out
for p in haoma-text haoma-notes; do
	f=$(echo "$work"/repo/*/x86_64/"$p-$pkgver"-r*.apk)
	apk verify "$f"
	cp "$f" "out/$p-$TAG-alpine$ALPINE-x86_64.apk"
done
