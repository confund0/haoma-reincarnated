#!/bin/sh
# Builds the debs of $TAG from this tree, in a fresh Debian container.
# Needs TAG and DEBIAN; the packages go to out/.
set -eu

debver=$(printf '%s' "${TAG#v}" | tr - '~')-1
head -n 1 packaging/debian/changelog | grep -qF "haoma ($debver)" || { echo "FATAL: debian/changelog version is not $debver" >&2; exit 1; }

export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q --no-install-recommends build-essential devscripts equivs lintian
mk-build-deps -i -r -t 'apt-get -y -q --no-install-recommends' packaging/debian/control

# The build runs as a normal user, as on Debian's buildds: root ignores
# file modes, so a build as root tests less. debian/control has
# Rules-Requires-Root: no, so no fakeroot is needed.
useradd -m builder
work=/home/builder/work
tree=$work/haoma-${TAG#v}
mkdir -p "$work"
cp -a . "$tree"
rm -rf "$tree/debian" "$tree/out"
cp -a packaging/debian "$tree/debian"
chmod +x "$tree/debian/rules"
chown -R builder:builder "$work"
su builder -c "cd $tree && dpkg-buildpackage -us -uc -b"

lintian --tag-display-limit 0 "$work"/haoma_"$debver"_*.changes > "$work/lintian.log" 2>&1 || true
if grep -E '^[EW]:' "$work/lintian.log"; then
	echo "FATAL: lintian errors or warnings" >&2
	exit 1
fi

mkdir -p out
for p in haoma-text haoma-notes; do
	cp "$work/${p}_${debver}_amd64.deb" "out/$p-$TAG-debian$DEBIAN-amd64.deb"
done
