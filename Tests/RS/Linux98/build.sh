#!/bin/bash
# NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
# Only run inside the disposable, disconnected i386 build machine.
set -e
export ARCH=i386 TZ=UTC
ln -s busybox /bin/pwd
hostname rsbuilder
printf '#!/bin/sh\nexec /bb/date -u -d @997660800 "$@"\n' > /bin/date
chmod 755 /bin/date

mkdir -p rom/sbin rom/dev rom/proc
mknod rom/dev/console c 5 1
mknod rom/dev/null c 1 3
mknod rom/dev/tty1 c 4 1
gcc -static -fomit-frame-pointer -march=i386 -fno-builtin -O2 -Wall \
    -nostdlib -Wl,-e,_start -s -o rom/sbin/init init.c
genromfs -d rom -V NP2A-RS -f initrd

tar -xjf linux-2.4.7.tar.bz2
cd linux
patch -s -p1 < ../pc98.diff
# Optional comparison only, following the 2002 report by Kip Walker.
# https://lkml.iu.edu/0203.0/1036.html
if test -f ../keep-idle; then
    test "$(grep -c '^void __init init_idle(void)$' kernel/sched.c)" = 1
    /bb/sed -i 's/^void __init init_idle(void)$/void init_idle(void)/' kernel/sched.c
fi
cp ../base.config .config
yes '' | make oldconfig >/configlog 2>&1 || { tail -30 /configlog; exit 1; }
make dep >/deplog 2>&1 || { tail -30 /deplog; exit 1; }
GZIP=-n make -j4 bzImage ROOT_DEV=FLOPPY >/buildlog 2>&1 || {
    grep -iE 'not found|no such|undefined reference|cannot |error|missing|fatal' /buildlog | head -18
    tail -10 /buildlog
    exit 1
}
tail -5 /buildlog
awk '$3=="init_idle" || $3=="__init_begin" || $3=="__init_end" { print $3, $1 }' System.map

sendfile() {
    echo "SEND $1"
    /bb/base64 "$2"
    echo FINISH
}
sendfile config .config
sendfile initrd ../initrd
sendfile bzImage arch/i386/boot/bzImage
