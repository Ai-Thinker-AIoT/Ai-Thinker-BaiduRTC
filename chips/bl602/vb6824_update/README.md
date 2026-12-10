# VB6824 voice firmware

`default_v2.1_update.bin` is the voice firmware for the VB6824 module used on
the AI-WB2 series. The BL602 build reads `VBFW_SERVER` from
`chips/bl602/build/proj_config.mk` and writes this file to the media partition
when flashing.

Current version: v2.1, 864,505 B.

When updating the voice firmware, place the new package in this directory and
update `VBFW_SERVER` to match the file name:

```text
default_<version>_update.bin
```
