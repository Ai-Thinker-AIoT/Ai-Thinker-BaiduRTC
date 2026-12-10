# 7014 OTA package

`7014_ota_<version>.bin` is the serial OTA package for the 7014 voice module.
The BL616CL firmware stores it in the media partition and sends it to the voice
module when the package version is newer than the running firmware.

## Files

- `7014_ota_1.0.24.bin`: current package, header `1.0.24+2B661DB5`, 910,181 B.
- `version.txt`: base version used by the build and flash scripts.

## Package header

```text
AXK VOICE VB7014 <version>[+<build>] <MD5> <length:8hex> <crc:4hex> VB7014 
```

`<version>` is the base version. `<build>` is an optional 1-8 digit hexadecimal
build identifier. The header is followed by the raw `db_update_data.bin`
payload. The checksum is CRC16-CCITT; the initial value is `0x0000`. If the
device returns `0x88`, regenerate the package with initial value `0xFFFF`.

## Update

1. Set `version.txt` to the new base version.
2. Add the package as `7014_ota_<version>.bin`, or rebuild it from
   `db_update_data.bin`:

   ```sh
   make CHIP=bl616cl 7014-ota AXK_7014_OTA_PAYLOAD=<db_update_data.bin> \
       AXK_7014_BUILD_ID=<build-id>
   ```

   Without `AXK_7014_BUILD_ID`, the package uses the older format and compares
   versions only.
3. Flash with `make CHIP=bl616cl flash p=/dev/ttyACM0`. The build checks the
   header, length, MD5, CRC and media partition limit before writing.

## Check

```sh
python3 tools/make_7014_ota.py --check-package --version <version> \
    --build-id <build-id> --output chips/bl616cl/7014_update/7014_ota_<version>.bin
```

The `--build-id` argument is optional. `flash` and `whole-flash` run the same
check automatically.
