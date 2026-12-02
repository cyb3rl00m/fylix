#!/usr/bin/env python3
"""Fake UDisks2 and KDE Connect D-Bus services for Fylix's tests.

Run on a private bus (DBUS_SESSION_BUS_ADDRESS); Fylix's test points both its
system and session bus at it. Calls that change something are appended to
<logdir>/calls.log so the test can check them.
"""
import os
import sys

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib

LOG_DIR = sys.argv[1]
U = "org.freedesktop.UDisks2"
ROOT = "/org/freedesktop/UDisks2"


def log(line):
    with open(os.path.join(LOG_DIR, "calls.log"), "a") as f:
        f.write(line + "\n")


def mounts(*points):
    return dbus.Array([dbus.ByteArray(p.encode() + b"\0") for p in points], signature="ay")


def block(device, usage, fstype, label, size, drive, mount_points, part_type="", ignore=False):
    interfaces = {
        U + ".Block": {
            "Device": dbus.ByteArray(device.encode() + b"\0"),
            "IdUsage": usage,
            "IdType": fstype,
            "IdLabel": label,
            "HintIgnore": dbus.Boolean(ignore),
            "HintName": "",
            "Size": dbus.UInt64(size),
            "Drive": dbus.ObjectPath(drive),
        },
    }
    if usage == "filesystem":
        interfaces[U + ".Filesystem"] = {"MountPoints": mounts(*mount_points)}
    if part_type:
        interfaces[U + ".Partition"] = {"Type": part_type}
    return interfaces


def drive(model, removable, usb):
    return {
        U + ".Drive": {
            "Model": model,
            "Removable": dbus.Boolean(removable),
            "MediaRemovable": dbus.Boolean(removable),
            "Ejectable": dbus.Boolean(removable),
            "CanPowerOff": dbus.Boolean(usb),
            "ConnectionBus": "usb" if usb else "",
        }
    }


GB = 1000 ** 3
NVME = ROOT + "/drives/Samsung_SSD"
USB = ROOT + "/drives/SanDisk_Cruzer"
WIN = ROOT + "/drives/WD_Blue"
OBJECTS = {
    NVME: drive("Samsung SSD 980", False, False),
    USB: drive("Cruzer Blade", True, True),
    WIN: drive("WD Blue", False, False),
    ROOT + "/block_devices/nvme0n1p2": block("/dev/nvme0n1p2", "filesystem", "btrfs", "", 500 * GB, NVME,
                                             ["/home", "/", "/var/log"]),
    ROOT + "/block_devices/nvme0n1p1": block("/dev/nvme0n1p1", "filesystem", "vfat", "", GB // 2, NVME,
                                             ["/boot/efi"], "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"),
    ROOT + "/block_devices/nvme0n1p3": block("/dev/nvme0n1p3", "other", "swap", "", 8 * GB, NVME, []),
    ROOT + "/block_devices/sda1": block("/dev/sda1", "filesystem", "exfat", "USBSTICK", 64 * GB, USB, []),
    ROOT + "/block_devices/sdb1": block("/dev/sdb1", "filesystem", "ntfs", "Windows", 1000 * GB, WIN, [],
                                        "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"),
    ROOT + "/block_devices/sdb2": block("/dev/sdb2", "filesystem", "ntfs", "Recovery", GB, WIN, [],
                                        "de94bba4-06d1-4d40-a16a-bfd50179d6ac"),
    ROOT + "/block_devices/loop0": block("/dev/loop0", "filesystem", "squashfs", "", GB, "/", ["/snap/core/1"]),
    ROOT + "/block_devices/loop1": block("/dev/loop1", "filesystem", "squashfs", "", GB, "/", []),
    ROOT + "/block_devices/sdc1": block("/dev/sdc1", "filesystem", "ext4", "Ignored", GB, "/", [], ignore=True),
}


class Manager(dbus.service.Object):
    @dbus.service.method("org.freedesktop.DBus.ObjectManager", out_signature="a{oa{sa{sv}}}")
    def GetManagedObjects(self):
        return OBJECTS


class UDisksObject(dbus.service.Object):
    def __init__(self, bus, path):
        super().__init__(bus, path)
        self.path = path

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        return OBJECTS[self.path][interface][name]

    @dbus.service.method(U + ".Filesystem", in_signature="a{sv}", out_signature="s")
    def Mount(self, options):
        label = OBJECTS[self.path][U + ".Block"]["IdLabel"]
        point = "/run/media/me/" + label
        OBJECTS[self.path][U + ".Filesystem"]["MountPoints"] = mounts(point)
        log("Mount " + self.path)
        return point

    @dbus.service.method(U + ".Filesystem", in_signature="a{sv}")
    def Unmount(self, options):
        OBJECTS[self.path][U + ".Filesystem"]["MountPoints"] = mounts()
        log("Unmount " + self.path)

    @dbus.service.method(U + ".Drive", in_signature="a{sv}")
    def PowerOff(self, options):
        log("PowerOff " + self.path)

    @dbus.service.method(U + ".Drive", in_signature="a{sv}")
    def Eject(self, options):
        log("Eject " + self.path)


KC = "org.kde.kdeconnect"
PHONE = "/modules/kdeconnect/devices/abc123"
PHONE_ROOT = os.path.join(LOG_DIR, "phone")
phone_mounted = [False]


class KdeConnectDaemon(dbus.service.Object):
    @dbus.service.method(KC + ".daemon", in_signature="bb", out_signature="as")
    def devices(self, only_reachable, only_paired):
        return ["abc123"]


class KdeConnectDevice(dbus.service.Object):
    @dbus.service.method(KC + ".device", in_signature="s", out_signature="b")
    def hasPlugin(self, name):
        return name == "kdeconnect_sftp"

    @dbus.service.method("org.freedesktop.DBus.Properties", in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        return {"name": "Galaxy S25 FE"}[name]


class KdeConnectSftp(dbus.service.Object):
    @dbus.service.method(KC + ".device.sftp", out_signature="b")
    def isMounted(self):
        return phone_mounted[0]

    @dbus.service.method(KC + ".device.sftp", out_signature="s")
    def mountPoint(self):
        return PHONE_ROOT

    @dbus.service.method(KC + ".device.sftp", out_signature="b")
    def mountAndWait(self):
        os.makedirs(os.path.join(PHONE_ROOT, "storage/emulated/0"), exist_ok=True)
        phone_mounted[0] = True
        log("PhoneMount")
        return True

    @dbus.service.method(KC + ".device.sftp", out_signature="a{sv}")
    def getDirectories(self):
        return {os.path.join(PHONE_ROOT, "storage/emulated/0"): "All files"}

    @dbus.service.method(KC + ".device.sftp", out_signature="s")
    def getMountError(self):
        return ""

    @dbus.service.method(KC + ".device.sftp")
    def unmount(self):
        phone_mounted[0] = False
        log("PhoneUnmount")


def main():
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    names = [dbus.service.BusName(U, bus), dbus.service.BusName(KC, bus)]
    objects = [Manager(bus, ROOT)] + [UDisksObject(bus, path) for path in OBJECTS]
    objects += [KdeConnectDaemon(bus, "/modules/kdeconnect"), KdeConnectDevice(bus, PHONE),
                KdeConnectSftp(bus, PHONE + "/sftp")]
    print("ready", flush=True)
    GLib.MainLoop().run()
    del names, objects


if __name__ == "__main__":
    main()
