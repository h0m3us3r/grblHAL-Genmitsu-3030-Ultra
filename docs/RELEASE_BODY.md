grblHAL for the **Genmitsu 3030-PROVer Ultra** (controller board RYC-GC4D3-V7.1). Full instructions:
[README](../../blob/genmitsu-3030-ultra/README.md).

**Download `firmware.bin` below.** Don't rename it.

- **First install from the stock firmware:** copy `firmware.bin` to the root of the microSD card, put the card in
  the offline Controller, connect the Controller, then switch the machine off (24 V) and unplug USB, and switch it back
  on. The Controller shows the update progress; the file is deleted from the card when it is done.
- **Updating from an earlier version of this firmware:** press the E-stop, then
  `python3 genmitsu-flash.py firmware.bin` (from `scripts/`, needs `pip install pyserial`), then release the E-stop
  and reset. Or use the SD card as above. Your settings are kept.

`SHA256SUMS` lets you check the download: `sha256sum -c SHA256SUMS`.
