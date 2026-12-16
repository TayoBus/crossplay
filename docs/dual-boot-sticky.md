# Dual boot: CrossPlay + Muse Gadget on the reTerminal Sticky

CrossPlay runs from `app0`, Muse Gadget firmware from `app1`. Settings >
Switch Firmware appears when the other slot holds a valid app and restarts
into it. Self-update paths (OTA, SD firmware update, shared flasher) refuse
to write when the destination slot holds a different firmware, so an update
can never overwrite the neighbour. Update CrossPlay by flashing the raw
`.bin` from the `dev-latest` prerelease app-only; never flash the CI
artifact zip.

## Partition table v3

Sticky envs build with `partitions_sticky.csv`: two 7.94 MB slots
(`app0` 0x10000, `app1` 0x800000), `nvs` 0x9000, `otadata` 0xe000, and
`muse_nvs` at 0xFF0000 instead of coredump. The v2 layout (CrossPoint +
Muse) had 6.25 MB slots (`app0` 0x10000, `app1` 0x650000) plus a 3.375 MB
spiffs partition at 0xC90000; `nvs`, `otadata` and `muse_nvs` keep their
offsets across v2 -> v3, so Muse's token and pairing survive.

## Migrating v2 -> v3 (one time, over USB)

Back up first. The order below is chosen so that at every interruption
point at least one slot holds a bootable firmware, and the slot otadata
points at is never the one being written. (The bootloader at 0x0 is never
touched, so ROM serial recovery is available regardless; this order means
you should never need it.) Plain esptool at 230400 baud; faster rates were
unstable on this unit.

1. Write Muse to its v3 home first, while the v2 table is still in place:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x800000 muse-sticky-dualboot.bin
   ```

   Under v2, 0x800000 sits inside the old `app1` (0x650000 + 0x640000 =
   0xC90000), so this overwrites the tail of the old Muse image — old Muse
   no longer boots — and, if the image is large enough to reach past
   0xC90000, part of the spiffs font blob cache, which is expendable and
   regenerates. CrossPoint in `app0` is untouched and still boots, and
   `muse_nvs` at 0xFF0000 is out of reach of any image that fits the v3
   slot. Power loss here: CrossPoint boots; just rerun this step.

2. Write the v3 partition table:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x8000 partition-table-sticky-dualboot-v3.bin
   ```

   Now both slots are valid under v3: CrossPoint's image still sits at
   `app0` 0x10000 and the new Muse copy is `app1` at 0x800000. (CrossPoint
   under v3 has no spiffs partition, so its FlashBlobCache gives up and
   font shaping blobs are recomputed instead of cached — degraded, not
   broken; see Rollback.) Power loss here: either firmware boots.

3. Reboot and use Settings > Switch Firmware to boot Muse once. This
   verifies the relocated Muse image actually runs before anything else
   is destroyed, and it pins otadata to `app1`, so the next step never
   writes the slot the bootloader will pick.

4. Write CrossPlay to `app0`. At 7,425,216 bytes it runs past the old
   0x650000 boundary, which is fine now that Muse lives at 0x800000:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x10000 crossplay-sticky-dev.bin
   ```

   Power loss here: `app0` is invalid, but otadata points at Muse in
   `app1`, which boots; rerun this step to finish.

5. Erase otadata last, so the first v3 boot lands in CrossPlay:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 erase-region 0xe000 0x2000
   ```

   Erased otadata makes the bootloader pick `app0`. From there, Switch
   Firmware moves between CrossPlay and Muse as usual. The Muse app
   image itself is unchanged by the migration; only its slot moved from
   0x650000 to 0x800000.

Do not reorder these steps. Writing CrossPlay before Muse (the obvious
table -> app0 -> app1 sequence) overwrites the old Muse image at
0x650000 while `app1` under v3 is still mid-image garbage, so a power
loss mid-CrossPlay leaves both slots unbootable and only serial recovery.
Writing the table before Muse is survivable but leaves a window where
CrossPoint is the only valid image and the CrossPlay step depends on
bootloader fallback from an erased otadata instead of a pinned slot.

## Rollback to CrossPoint (v3 -> v2)

Flashing CrossPoint into the v3 `app0` alone is not a rollback: v3 has no
spiffs partition, so CrossPoint's FlashBlobCache finds no partition to
open and gives up — SD-card font shaping blobs are recomputed on use
instead of served from the flash cache. Restoring CrossPoint properly
means restoring the v2 table too. Mirror the migration order, safest
first:

1. Boot Muse via Switch Firmware so otadata is pinned to `app1`, then
   write Muse back to its v2 home. Under v3, 0x650000 is inside `app0`
   and the CrossPlay image extends past it, so this destroys CrossPlay;
   Muse at 0x800000 is untouched and keeps booting:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x650000 muse-sticky-dualboot.bin
   ```

2. Write the v2 partition table. `app1` is now Muse at 0x650000 again;
   `app0` holds the truncated CrossPlay head and is invalid, but otadata
   still points at Muse:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x8000 partition-table-sticky-dualboot-v2.bin
   ```

3. Write CrossPoint to `app0` (it must fit the 6.25 MB v2 slot, as it did
   before the migration). Power loss here: Muse still boots via otadata;
   rerun this step:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x10000 crosspoint-sticky-dev.bin
   ```

4. Erase otadata last so the device boots CrossPoint:

   ```sh
   esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 erase-region 0xe000 0x2000
   ```

The spiffs region at 0xC90000 exists again under v2, but its old contents
were overwritten during the migration, so the font blob cache starts cold
and rebuilds itself; nothing else lived there. `nvs`, `otadata` and
`muse_nvs` never moved, so Muse's token and pairing survive the round
trip. Note the CrossPlay image (7,425,216 bytes) does not fit a 6.25 MB
v2 slot, so returning to CrossPlay means redoing the v2 -> v3 migration.
