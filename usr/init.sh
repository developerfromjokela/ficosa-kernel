#!/bin/busybox sh

MOUNT="/bin/busybox mount"
MKDIR="/bin/busybox mkdir"
MKNOD="/bin/busybox mknod"
TIME="/bin/busybox time"
GREP="/bin/busybox grep"
AWK="/bin/busybox awk"
SYNC="/bin/busybox sync"
CAT="/bin/busybox cat"
SED="/bin/busybox sed"
ECHO="/bin/busybox echo"
BASENAME="/bin/busybox basename"
MDEV="/bin/busybox mdev"
SWITCH_ROOT="/bin/busybox switch_root"

# Real root file system mount point.
ROOTFS_MNTPT="/mnt/rootfs"

# Default boot device
BOOTDEV="/dev/mtdblock2"

# Max size of /dev directory
DEVDIR_SIZE=262144

# This executable
this_e=$( ${BASENAME} $0 )

#
# Helper functions
#

do_essential()
{
    local ret=0

    ${MOUNT} -t devtmpfs devtmpfs /dev
    exec 0</dev/console
    exec 1>/dev/console
    exec 2>/dev/console

    ${MOUNT} -t proc proc /proc -o smackfsdef=_
    ${MOUNT} -t sysfs sysfs /sys
    ${MOUNT} -t debugfs debugfs /sys/kernel/debug

    return ${ret}
}

# root file system partition must be called rootfs
set_boot_dev()
{
    local ret=0
    local mtd_part_name=rootfs

    mtd_dev_num=$( ${CAT} /proc/mtd | \
                   ${GREP} ${mtd_part_name} | \
                   ${AWK} '{print $1}' | \
                   ${SED} 's/://g' | \
                   ${GREP} -o "[0-9]*" )

	BOOTDEV="/dev/mtdblock${mtd_dev_num}"

    return ${ret}
}

checkpoint_rootfs()
{
    local ret=0
    local mnt_time_ms=0

    ${MKDIR} -p ${ROOTFS_MNTPT}

    export mnt_time=$( ${TIME} ${MOUNT} -t yaffs2 ${BOOTDEV} ${ROOTFS_MNTPT} -o rw,tags-ecc-off 2>&1 | \
                       ${GREP} real | ${AWK} '{ print $3 }' | ${GREP} -oe '\([0-9.]*\)' )

    mnt_time_ms=$( ${AWK} 'BEGIN{print ENVIRON["mnt_time"] * 1000}' )

    # If mount time takes longer than 500ms, force check-pointing.
    if [ ${mnt_time_ms} -gt 500 ] ; then

        # This makes file system check pointed.
        ${SYNC}
    fi

    return ${ret}
}

# Check if root file system should be mounted read-only.
remount_rootfs_ro()
{
    local ret=0
    local A=$( ${CAT} /proc/cmdline | ${GREP} -o "rootfs_ro=true" )

    if [ "x${A}" == "xrootfs_ro=true" ] ; then
        # ${ECHO} "rootfs will be read-only."
        ${MOUNT} ${ROOTFS_MNTPT} -o remount,ro
    fi

    return ${ret}
}

create_devices()
{
    local ret=0

    # Mount mdev, kick hotplugging and start mdev.
    ${MOUNT} -t tmpfs mdev /dev -o rw,relatime,size=${DEVDIR_SIZE},mode=0755,smackfsdef='*'
    ${ECHO} "/sbin/mdev" > /proc/sys/kernel/hotplug
    ${MDEV} -s

    # Show mqueue stuff.
    ${MKDIR} -p /dev/mqueue
    ${MOUNT} -t mqueue none /dev/mqueue -o smackfsdef='*'

    # mount devpts for consoles and such.
    ${MKDIR} -p /dev/pts
    ${MOUNT} -t devpts none /dev/pts -o mode=0620,gid=5,smackfsdef='*'

    # Mount shared memory.
    ${MKDIR} -p /dev/shm
    ${MOUNT} -t tmpfs tmpfs /dev/shm -o mode=0777,smackfsdef='*'

    return ${ret}
}

mount_tmpfs()
{
    local ret=0

    # Need /run to be volatile.
    ${MOUNT} -t tmpfs tmpfs ${ROOTFS_MNTPT}/run -o mode=0755,nodev,nosuid,strictatime,smackfsdef='_'

    # Need /var to be volatile.
    ${MOUNT} -t tmpfs tmpfs ${ROOTFS_MNTPT}/var -o mode=0755,nodev,nosuid,strictatime,smackfsdef='_'

    # Do not restrict the size this file system.
    ${MOUNT} -t tmpfs tmpfs ${ROOTFS_MNTPT}/tmp -o mode=0755,nodev,nosuid,strictatime,smackfsdef='_'

    return ${ret}
}

create_early_dirs()
{
    local ret=0

    ${MKDIR} -p ${ROOTFS_MNTPT}/var/run/dbus
    ${MKDIR} -p ${ROOTFS_MNTPT}/var/lock/subsys
    ${MKDIR} -p ${ROOTFS_MNTPT}/var/log
    ${MKDIR} -p ${ROOTFS_MNTPT}/var/lib/urandom

    return ${ret}
}

move_mounts_to_real_root()
{
    local ret=0

    ${MOUNT} --move /dev ${ROOTFS_MNTPT}/dev
    ${MOUNT} --move /proc ${ROOTFS_MNTPT}/proc
    ${MOUNT} --move /sys ${ROOTFS_MNTPT}/sys

    return ${ret}
}

switch_to_real_root()
{
    local ret=0

    exec ${SWITCH_ROOT} ${ROOTFS_MNTPT} /sbin/init

    return ${ret}
}

init_main()
{
    local ret=0

    # list of methods to execute
    local method_list="
                       do_essential
                       set_boot_dev
                       checkpoint_rootfs
                       remount_rootfs_ro
                       create_devices
                       mount_tmpfs
                       create_early_dirs
                       move_mounts_to_real_root
                       switch_to_real_root
                      "

    for method in ${method_list} ; do
        # ${ECHO} "${this_e}: Executing ${method}... "
        ${method}
        if [ $? -ne 0 ] ; then return 1 ; fi
    done

    return ${ret}
}


#
# Entry point.
#
init_main
if [ $? -ne 0 ] ; then
    ${ECHO} "System error!"
    exit 1
fi
