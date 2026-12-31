#!/bin/sh
# From the checkout: build/recovery/rootfs.sh /tmp/opencode/ram
# Cross-install signed Alpine packages; run ARM checks with container-local QEMU.
set -eu
if [ "${1:-}" != --inside ]; then
    here=$(cd "$(dirname "$0")" && pwd)
    work=${1:-/work}
    mkdir -p "$work"
    exec docker run --rm -v "$here:/src:ro" -v "$(realpath "$work"):/work" \
        alpine:3.25 sh /src/rootfs.sh --inside "$(id -u):$(id -g)"
fi
set -o pipefail
apk add -q --no-cache cpio
if [ "$(uname -m)" != aarch64 ]; then
    apk add -q --no-cache qemu-aarch64
fi
apk --root /target --arch aarch64 --initdb --no-scripts \
    --keys-dir /usr/share/apk/keys/aarch64 --repositories-file /etc/apk/repositories \
    add --no-cache alpine-baselayout busybox busybox-extras openssh-server \
    ethtool iproute2-minimal tcpdump coreutils zstd util-linux-misc mtd-utils-misc mtd-utils-flash
cd /target
# Populate applet links without running foreign package triggers.
run() { chroot /target ${emulator:-} "$@"; }
if [ "$(uname -m)" != aarch64 ]; then
    emulator=/qemu-aarch64
    cp /usr/bin/qemu-aarch64 .
fi
for binary in busybox busybox-extras; do
    run /bin/$binary --list-full | while read -r applet; do
        if [ ! -e "$applet" ] && [ ! -L "$applet" ]; then
            mkdir -p "$(dirname "$applet")"
            ln -s /bin/$binary "$applet"
        fi
    done
done
grep -q '^sshd:' etc/passwd
sed -i 's/^root:[^:]*:/root::/' etc/shadow
mkdir -p var/empty run dev proc sys
mknod -m 600 dev/console c 5 1
mknod -m 666 dev/null c 1 3
mknod -m 666 dev/urandom c 1 9
chmod 555 var/empty
cat > etc/ssh/sshd_config <<'EOF'
HostKey /run/ssh_host_ed25519_key
AllowUsers root
PermitRootLogin yes
PasswordAuthentication yes
PermitEmptyPasswords yes
KbdInteractiveAuthentication no
Subsystem sftp internal-sftp
EOF
cat > etc/inittab <<'EOF'
::respawn:/bin/cttyhack /bin/sh -il
::shutdown:/bin/sync
EOF
install -m 755 /src/init init
cp -R /src/www www
chmod 755 www/cgi-bin/*
run /bin/sh -n /init
run /usr/bin/ssh-keygen -q -t ed25519 -N '' -f /run/ssh_host_ed25519_key
run /usr/sbin/sshd -t
rm run/ssh_host_ed25519_key*
run /bin/sh -ec 'for cmd in ssh-keygen sshd httpd ip udhcpc ethtool mtd_debug flashcp cmp dd zstd losetup; do command -v "$cmd"; done'
run /bin/ash -n /www/cgi-bin/api
rm -f qemu-aarch64
rm -rf lib/apk usr/share/man usr/share/doc
find . -print0 | sort -z | cpio --null --create --format=newc --owner=0:0 \
    --reproducible --quiet > /work/recovery.cpio.tmp
chown "$2" /work/recovery.cpio.tmp
mv /work/recovery.cpio.tmp /work/recovery.cpio
