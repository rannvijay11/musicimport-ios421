# MusicImport for iOS 4.2.1 (iPod touch 2G)

Imports MP3 and M4A files into the stock iPod/Music library on iPod touch 2G
(`iPod2,1`, armv6, iOS 4.2.1 / 8C148). Includes:

- `musicimport` standalone CLI (`info`, `import`, `check`)
- MobileSubstrate tweak for iFile (`eu.heinelt.ifile` 2.2.0-1) that enables
  the "Add to iPod Library" row and routes the import action to the importer
- Tag and embedded cover-art support (ID3v2.2/2.3/2.4, ID3v1, MP4/M4A `ilst`)

## Artifacts

Built artifacts are in `/storage/emulated/0/Documents/OpenCode/build/`:

| File | Purpose |
| --- | --- |
| `build/musicimport_0.1.0_iphoneos-arm.deb` | Cydia package (CLI + iFile tweak) |
| `build/musicimport` | armv6 CLI executable (`/usr/bin/musicimport`) |
| `build/musicimport.dylib` | MobileSubstrate tweak (`/Library/MobileSubstrate/DynamicLibraries/musicimport.dylib`) |

The binaries are ad-hoc signed with a legacy iOS 4 era CodeDirectory
(version `0x20001`, SHA-1, built by `scripts/adhoc_sign.py`).

## Build

Everything builds locally without Xcode/Theos/an iOS SDK:

```sh
cd /storage/emulated/0/Documents/OpenCode
make clean all        # cross-compile + ad-hoc sign armv6 CLI and dylib
make verify           # check ARMv6, iOS 4.2.1 min version, legacy signature, ARMv7 scan
make test             # host-side MP3/M4A parser unit tests
make package          # verify, then build .deb (gzip control/data archives)
```

`make all` and `make package` run `make verify` automatically. The verifier
checks the Mach-O header, `LC_VERSION_MIN_IPHONEOS` 4.2.1, the embedded
CodeDirectory (version `0x20001`, ad-hoc, SHA-1 page hashes), and scans the
disassembly for common ARMv7-only mnemonics.

Requirements on the build host:

- `clang` with armv6 target support
- cctools-port `ld64` (default path
  `$(HOME)/usr/tmp/opencode/cctools-port/cctools/ld64/src/ld/ld`;
  override with `make LD64=/path/to/ld`)
- `python3`, `dpkg-deb`; optional `llvm-objdump` for the ARMv7 instruction scan
- Minimal SDK replacement headers in `include/`

## Install on the iPod

### Option A: Cydia package over SSH

```sh
scp build/musicimport_0.1.0_iphoneos-arm.deb root@<IPOD_IP>:/tmp/
ssh root@<IPOD_IP>
dpkg -i /tmp/musicimport_0.1.0_iphoneos-arm.deb
killall -HUP SpringBoard     # respring to load the tweak into iFile
```

The package installs:

- `/usr/bin/musicimport`
- `/Library/MobileSubstrate/DynamicLibraries/musicimport.dylib`
- `/Library/MobileSubstrate/DynamicLibraries/musicimport.plist`
  (filtered to bundle `eu.heinelt.ifile`)

### Option B: Manual copy

```sh
scp build/musicimport root@<IPOD_IP>:/usr/bin/musicimport
scp build/musicimport.dylib root@<IPOD_IP>:/Library/MobileSubstrate/DynamicLibraries/
scp packaging/Library/MobileSubstrate/DynamicLibraries/musicimport.plist \
    root@<IPOD_IP>:/Library/MobileSubstrate/DynamicLibraries/
ssh root@<IPOD_IP> 'chmod 755 /usr/bin/musicimport /Library/MobileSubstrate/DynamicLibraries/musicimport.dylib; killall -HUP SpringBoard'
```

## Back up before the first write

Always back up the library before letting the importer write to it:

```sh
ssh root@<IPOD_IP>
TS=$(date +%Y%m%d-%H%M%S)
mkdir -p /var/mobile/MusicImportBackup
cp -a /var/mobile/Media/iTunes_Control "/var/mobile/MusicImportBackup/iTunes_Control.$TS"
[ -d /var/mobile/Media/Purchases ] && cp -a /var/mobile/Media/Purchases "/var/mobile/MusicImportBackup/Purchases.$TS"
sync
```

Restore by copying the backup back and respringing/rebooting.

## Usage

### CLI

Run as root or mobile (files/directories created as root are automatically
chowned to `mobile:mobile` 501:501):

```sh
musicimport check
musicimport info /var/mobile/Media/DCIM/song.mp3
musicimport import /var/mobile/Media/DCIM/song.mp3
musicimport /var/mobile/Media/DCIM/song.m4a
```

- `check` prints MusicLibrary class/status, the resolved library and Media
  paths, and whether the tweak/plist/iFile binary are installed.
- `info` parses and prints tags, duration, and artwork size without writing.
- `import` copies the audio to `/var/mobile/Media/Purchases/mi-<id>.<ext>`,
  inserts it through `ML3MusicLibrary` (`insertItemFromPurchaseFolder:
  withItemProperties:`) inside `performTransactionWithBlock:`, processes
  embedded artwork into `Purchases/MobileArtworkDB`, and posts a change
  notification.

### iFile UI

After respringing, open any `.mp3` or `.m4a` in iFile, open its Attributes
panel (or the audio player's options), and tap **Add to iPod Library**.
The import runs in the background and reports success or failure with an
alert. Check Console/`/var/log/syslog` for `[MusicImport]` log lines if
something fails.

### Seeing the result in the Music app

The stock Music app may need to be relaunched (or the device respringed) to
show newly imported tracks. After that, verify the track appears with its
title/artist/album tags, plays correctly, and shows cover art.

## How it works

- Hooks `-[AppDelegate existsGremlin]` to return `YES` and
  `-[AppDelegate importFileToIPodLib:]` to start `MIImportFile()` on a
  background thread with a main-thread `UIAlertView` result.
- `MIImportFile()` parses metadata using the portable C parser in
  `src/metadata.c`, copies the asset into `<Media>/Purchases/`, and calls
  the iOS 4.2.1 private `MusicLibrary.framework` API
  `-[ML3MusicLibrary insertItemFromPurchaseFolder:withItemProperties:]`
  inside `-[ML3MusicLibrary performTransactionWithBlock:]`.
- `ML3MusicLibrary` creates/links the genre, artist, album, composer, track,
  and purchased-playlist entries and commits the transaction.
- Artwork is processed via `ArtworkCache_ProcessArtworkData` resolved with
  `dlsym` from `ArtworkCache.framework`.
- The metadata dictionary includes nested
  `com.apple.iTunesStore.downloadInfo` with `mediaAssetFilename`; no
  `trackPersistentID` is supplied so the library generates one.
- Library reload behavior was checked in disassembly: `reloadPurchasedContent`
  only processes purchased-content XML files when present and does not
  delete existing library rows. Persistence across Music app relaunch,
  respring, and reboot still needs confirmation on the device.

## Device verification checklist

1. `musicimport check` — confirm classes found, paths correct, tweak files
   listed as `exists`.
2. `musicimport info <file>` — confirm tags/duration/artwork parse.
3. `musicimport import <file>` — confirm `OK`, note item/persistent ID.
4. Confirm `Purchases/mi-*.mp3` (or `.m4a`) exists and `Purchases/MobileArtworkDB`
   was created/updated for files with cover art.
5. Optional: inspect `Library.itdb` (`sqlite3 ... ".tables"` and query the
   `item`/`ota_items` tables) to confirm new rows.
6. Relaunch Music app / respring; confirm the track plays and tags/artwork
   are correct.
7. Respring and reboot; confirm the track still appears.
8. Open an MP3/M4A in iFile, use **Add to iPod Library**, confirm the
   progress/result alert and that the track appears in Music.

## v1 limitations

- Single-file import only; batch/folder import and in-app metadata editing
  are not implemented.
- Only `.mp3` and `.m4a` are accepted.
- DRM-protected purchases and video files are not supported.
- Exact runtime behavior on the device (especially artwork cache integration
  and persistence) still needs hardware testing against the backup above.
