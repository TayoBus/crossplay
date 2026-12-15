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
Muse) had 6.25 MB slots plus spiffs; `nvs`, `otadata` and `muse_nvs` keep
their offsets across v2 -> v3, so Muse's token and pairing survive.

## Migrating v2 -> v3 (one time, over USB)

Back up first. Then, with plain esptool at 230400 baud (faster rates were
unstable on this unit):

```sh
esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x8000 partition-table-sticky-dualboot-v3.bin
esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x10000 crossplay-sticky-dev.bin
esptool --chip esp32s3 -p /dev/cu.usbmodem5CE61200721 -b 230400 write-flash 0x800000 muse-sticky-dualboot.bin
```

The Muse app image is unchanged, only its slot moves from 0x650000 to
0x800000. Set otadata to the slot you want first, or use the Switch
Firmware menu after booting either side. Rollback: flash the v2 table,
CrossPoint to 0x10000 and Muse to 0x650000.
