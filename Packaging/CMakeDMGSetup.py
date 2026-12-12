# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

from contextlib import ExitStack
import ctypes
import os
from pathlib import Path
import sys

from ds_store import DSStore, DSStoreEntry
from ds_store.store import ILocCodec, PlistCodec


def background_alias(path):
    # Finder's icvp.backgroundImageAlias expects a classic Alias Manager
    # record. The native API can include a reference to the backing disk image.
    services = ctypes.CDLL(
        "/System/Library/Frameworks/CoreServices.framework/CoreServices"
    )
    # An AliasHandle points to a pointer to the record bytes. Declare the
    # native signatures so ctypes preserves pointers and sizes on 64-bit macOS.
    handle_type = ctypes.POINTER(ctypes.c_void_p)
    services.FSNewAliasFromPath.argtypes = (
        ctypes.c_char_p,
        ctypes.c_char_p,
        ctypes.c_uint32,
        ctypes.POINTER(handle_type),
        ctypes.POINTER(ctypes.c_ubyte),
    )
    services.FSNewAliasFromPath.restype = ctypes.c_int32
    services.GetAliasSize.argtypes = (handle_type,)
    services.GetAliasSize.restype = ctypes.c_long
    services.DisposeHandle.argtypes = (handle_type,)
    services.DisposeHandle.restype = None

    handle = handle_type()
    try:
        status = services.FSNewAliasFromPath(None, path, 0, ctypes.byref(handle), None)
        if status != 0 or not handle or not handle[0]:
            raise RuntimeError(
                f"Could not create Finder background alias (OSStatus {status})."
            )
        return ctypes.string_at(handle[0], services.GetAliasSize(handle))
    finally:
        if handle:
            services.DisposeHandle(handle)


def background_bookmark(path):
    # The Finder-generated store also records a modern URL bookmark in
    # pBBk/pBB0, separately from the classic alias in the icon-view settings.
    foundation = ctypes.CDLL(
        "/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation"
    )
    ref = ctypes.c_void_p
    foundation.CFURLCreateFromFileSystemRepresentation.argtypes = (
        ref,
        ctypes.c_char_p,
        ctypes.c_long,
        ctypes.c_ubyte,
    )
    foundation.CFURLCreateFromFileSystemRepresentation.restype = ref
    foundation.CFURLCreateFileReferenceURL.argtypes = (ref, ref, ctypes.POINTER(ref))
    foundation.CFURLCreateFileReferenceURL.restype = ref
    foundation.CFURLCreateBookmarkData.argtypes = (
        ref,
        ref,
        ctypes.c_ulong,
        ref,
        ref,
        ctypes.POINTER(ref),
    )
    foundation.CFURLCreateBookmarkData.restype = ref
    foundation.CFDataGetBytePtr.argtypes = (ref,)
    foundation.CFDataGetBytePtr.restype = ref
    foundation.CFDataGetLength.argtypes = (ref,)
    foundation.CFDataGetLength.restype = ctypes.c_long
    foundation.CFRelease.argtypes = (ref,)
    foundation.CFRelease.restype = None

    with ExitStack() as resources:
        url = foundation.CFURLCreateFromFileSystemRepresentation(
            None, path, len(path), 0
        )
        if not url:
            raise RuntimeError("Could not create Finder background URL.")
        resources.callback(foundation.CFRelease, url)
        # Bookmark the actual file on the mounted volume, so its identity is
        # recorded alongside the path.
        file_reference = foundation.CFURLCreateFileReferenceURL(None, url, None)
        if not file_reference:
            raise RuntimeError("Could not create Finder background file reference.")
        resources.callback(foundation.CFRelease, file_reference)

        # Match Finder's bookmark options. A DMG layout needs the file
        # reference, not a sandbox extension from the packaging machine.
        minimal_bookmark = 1 << 9
        without_implicit_security_scope = 1 << 29
        data = foundation.CFURLCreateBookmarkData(
            None,
            file_reference,
            minimal_bookmark | without_implicit_security_scope,
            None,
            None,
            None,
        )
        if not data:
            raise RuntimeError("Could not create Finder background bookmark.")
        resources.callback(foundation.CFRelease, data)
        return ctypes.string_at(
            foundation.CFDataGetBytePtr(data), foundation.CFDataGetLength(data)
        )


def write_layout(mount_point):
    background = mount_point / ".background" / "background.tif"
    if not background.is_file():
        raise SystemExit(f"The mounted CMake DMG must contain {background}.")

    path = os.fsencode(background)
    # Match the window and icon-view dictionaries saved by Finder, including
    # the default values it writes even when a picture is the background.
    window_settings = {
        "WindowBounds": "{{400, 303}, {500, 365}}",
        "ShowStatusBar": False,
        "ShowToolbar": False,
        "ShowSidebar": False,
        "ShowTabView": False,
        "ContainerShowSidebar": False,
    }
    icon_settings = {
        "viewOptionsVersion": 1,
        "backgroundType": 2,
        "backgroundImageAlias": background_alias(path),
        "backgroundColorRed": 1.0,
        "backgroundColorGreen": 1.0,
        "backgroundColorBlue": 1.0,
        "arrangeBy": "none",
        "iconSize": 128.0,
        "gridSpacing": 100.0,
        "gridOffsetX": 0.0,
        "gridOffsetY": 0.0,
        "textSize": 12.0,
        "labelOnBottom": True,
        "showIconPreview": True,
        "showItemInfo": False,
    }
    records = [
        DSStoreEntry(".", b"bwsp", PlistCodec, window_settings),
        DSStoreEntry(".", b"icvp", PlistCodec, icon_settings),
        DSStoreEntry(".", b"vSrn", b"long", 1),
        DSStoreEntry("Applications", b"Iloc", ILocCodec, (378, 200)),
        DSStoreEntry("CMake.app", b"Iloc", ILocCodec, (133, 200)),
    ]

    # Finder stores the bookmark in 1500-byte chunks: pBBk, pBB0, pBB1, ...
    # Use raw blobs because ds_store treats pBBk as a complete bookmark.
    bookmark = background_bookmark(path)
    chunk_size = 1500
    for index, offset in enumerate(range(chunk_size, len(bookmark), chunk_size)):
        code = f"pBB{index}".encode("ascii")
        if len(code) != 4:
            raise RuntimeError("Finder background bookmark is too large.")
        records.append(
            DSStoreEntry(".", code, b"blob", bookmark[offset : offset + chunk_size])
        )
    # Insert pBBk last so the writer never tries to decode a partial bookmark
    # while looking for the insertion point of another record.
    records.append(DSStoreEntry(".", b"pBBk", b"blob", bookmark[:chunk_size]))

    with DSStore.open(str(mount_point / ".DS_Store"), "w+") as store:
        for record in records:
            store.insert(record)


if __name__ == "__main__":
    write_layout(Path(sys.argv[1]))
