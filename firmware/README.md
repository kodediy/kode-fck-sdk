# firmware

The F\*CK module's own firmware, which this SDK talks to: `fck-c5` for the ESP32-C5 (U501) and `fck-nrf` for the nRF54L15 (U701), with the nRF's bootloader. An app on the Kode writes them into the module with `fck_flash()`.

`fck-c5` is at **0.3.0** and `fck-nrf` at **0.2.0**. Everything public starts at 0.x and becomes 1.0.0 when production is frozen.

Their images, as each release carries them (`SHA256SUMS` beside them) and as the modules leave the factory:

```
269aab515ae37e3d78aeef99642ef8a3cfb3b0cfdfb6a4491e6f3e02980f2dcd  fck-c5-bootloader.bin
5295e8c42d6fb5f95e4e8a185932c6191d27cfc5078322475347e40e71af815a  fck-c5-partition-table.bin
02fdcce1cf124e54746699497d5d8ad8a9c3e6d10341079f87e667853129431e  fck-c5.bin
689b0f12eb9eba0322ff94aef6264cf648daddbfdbd94d184d520f4716392841  fck-nrf.bin
```

`fck-c5` builds reproducibly with ESP-IDF v6.1 (`CONFIG_APP_REPRODUCIBLE_BUILD`): the bootloader and the table to these bytes anywhere, and the app to these bytes but for 65 of them, the ELF's SHA-256 its description carries (`app_elf_sha256`) and so the image's own checksum and SHA-256 at its end. The ELF's debug information differs from one machine to another (macOS and the Linux of CI); the code and data the C5 loads do not. Without those 65 bytes `fck-c5.bin` is:

```
97210829d5bb682f2182f69a9061a2f1c8a65c50c8f195bdf3b704e46471e9a1  fck-c5.bin, its content
```

and CI checks that a build still is (`tools/check_firmware.sh`). `fck-nrf.bin` is NCS v3.4.2's `zephyr.signed.bin`; NCS does not build the same bytes elsewhere, so a release attaches the one tried on modules (`tools/release_firmware.sh`). A change to either firmware moves its version and its line here.

Known gaps:

- The log of an app may say `i2c.master I2C hardware timeout detected` and then "the F\*CK lost power for a moment: it is set up again" when it starts. The module is found all the same.
- A Bluetooth scan that is cut short hands what it heard through `fck.h`, not through `fck_sys.h`: the extended layer sends no entries when the call fails.
- **`fck-nrf` answers the nRF54L15's anomaly 20 ("RADIO payload is not transmitted") the old way.** It starts the clock's PLL when it takes the crystal (`TASKS_PLLSTART`), as Nordic's `radio_test` sample did; Nordic's samples have since changed to constant latency for that anomaly, and this firmware has not. If the anomaly showed on a module, `rf ping` and `rf echo` would send a packet's preamble and not its payload, and every ping would end `ok=0`.

## What both keep

- **The radio settings, in one table per chip**: `fck-c5/main/fck_c5_limits.h` and `fck-nrf/src/fck_nrf_limits.h`. They are open: every channel and the chip's full power, for every country. **Which of them may be used where the module is depends on the country, and keeping to it is the responsibility of whoever uses the module.**
- **A version from one place** (`PROJECT_VER` in `fck-c5/CMakeLists.txt`, `fck-nrf/VERSION`), which says which build runs and nothing about what it does.
- **What they do, in `caps=`** of their info line: a word per command or ability. The SDK asks a firmware only for what it lists (`fck_drv_c5_has()`, `fck_drv_nrf_has()`), never by its version. A new ability is a new word; a word never changes its meaning.
- **A watchdog** that restarts a firmware whose command loop hangs, and the cause of the last start in the info line (`rst=`, `reset=`).
- **`#DONE <verb> rc=<n>` at the end of every line they are sent**, whatever it held: 0 done, 1 failed, 2 not understood. An empty line is answered with nothing.

| | `fck-c5` | `fck-nrf` |
|---|---|---|
| Info line | `#C5INFO fw=fck-c5 ver=0.3 chip= rev= mac= reg=ALL lim= caps= uptime_ms= rst=` | `#NRFINFO fw=fck-nrf ver=0.2.0 devid= reset= uptime_ms= map= caps=` |
| Its table is in force | `lim=ok`. `lim=` is anything else while Wi-Fi is not up with it (`wifi-loop`, `wifi-init`, `wifi-mode`, `wifi-start`) or names the setting the driver refused, and `scan` then refuses | always |
| `caps=` | `scan,chan,ble,bleadv,frames,gnss,wp,gtx,health` (0.1.0: without `bleadv` and `frames`) | `spec,off,power,echo,ping,sniff,scfg,saddr,done,wdt,echoidle,smp` (0.1.0: `eu` too) |
| What transmits | `scan`, actively on every channel: 2.4 GHz 1 to 14 and 5 GHz 36 to 177, at 20 dBm (0.2.0: 2.4 GHz 1 to 13 at 15 dBm, 5 GHz only listened to). `chan` surveys 2.4 GHz 1 to 13 and 25 channels of 5 GHz, as before, so that apps already built read it; `frames` takes every channel | `rf ping` and `rf echo on`, 2400 to 2500 MHz at up to 8 dBm (0.1.0: 2402 to 2480 MHz, 6 dBm); a packet the radio does not end is cut 0.3 ms after it; the responder stops after 60 s with no ping |

Within a start the info line says the same but for `uptime_ms=`, which is how the SDK tells a restart. What moves while the C5 runs is in `health` (`#C5HEALTH uptime_ms= rst= heap= heap_min=`).

The SDK also takes them as `c5_fck_agent` and `nrf_fck_agent`. A firmware of those names that prints no `caps=` is asked by its name and version.

## A firmware of your own

The module is open: either chip takes a firmware of yours (`fck_flash()`), and the SDK works with it as far as it speaks the same words.

- **Compatible** is a `caps=` in the info line, whatever the `fw=`: `#C5INFO fw=<its name> caps=<words>` or `#NRFINFO fw=<its name> caps=<words>`, printed at boot and for `info`, every command ended with `#DONE <command> rc=<n>`. The typed calls are sent for the words it lists, and expect the answers of the firmware here. With no `caps=` only `fck_command()` reaches it, the line as written.
- **The nRF has to say a line in the 9 s after it starts**, its `#NRFINFO` for one: `fck_flash()` listens for it to call the write good.
- **The radio is the firmware's.** The SDK reads none of `reg=`, `lim=` or `eu` to decide what it sends: what a firmware of yours transmits, and where, is yours, and so is the responsibility for it.

## fck-c5

ESP-IDF v6.1.

```
cd firmware/fck-c5
rm -f sdkconfig          # it would override sdkconfig.defaults
idf.py set-target esp32c5
idf.py build
```

| Image | Address |
|---|---|
| `build/bootloader/bootloader.bin` | 0x2000 |
| `build/partition_table/partition-table.bin` | 0x8000 |
| `build/fck-c5.bin` | 0x10000 |

The image declares the 4 MB of flash the module's ESP32-C5-MINI-1U-N4T2 has. The bootloader declares secure version 4, the highest there is, and burns nothing: ESP-IDF v6.1 only writes that number into the bootloader's header (read in its source). No eFuse is burnt by this firmware.

From 0.2.0 (`bleadv` in `caps=`), `ble scan` says what each advertiser sent: every `#BLE` line ends with `evt=` (the kind of its latest report), `first=` and `last=` (ms from the start of the scan) and, when a report carried any, `data=` (its bytes as sent, in hex). They are keys added to the line, so an SDK that does not know them reads the rest as before, and this SDK reads a `#BLE` with or without them (`fck_ble_device_t`). The scan is passive.

From 0.2.0 (`frames` in `caps=`), `frames ch=<n> [ms=250]` listens on one channel in promiscuous mode (receive only) and tells the frames it hears, one `#F <base64>` line each, then a `#FRAMES` summary. A run tells each sender once (and every deauthentication and disassociation) and counts the rest; no payload ever leaves the C5: each line carries the frame control, the channel, the RSSI, the length and the three addresses, and a short head - a beacon's or probe response's 12 fixed bytes and network name, a probe request's network name, a deauthentication's or disassociation's reason. A data frame has no head, nor does a protected management frame (802.11w).

## fck-nrf

nRF Connect SDK v3.4.2, with its Zephyr SDK (1.0.1). From the NCS workspace:

```
west build -p always -b nrf54l15dk/nrf54l15/cpuapp --sysbuild -d build-fck-nrf <sdk>/firmware/fck-nrf
```

| Output | What |
|---|---|
| `build-fck-nrf/fck-nrf/zephyr/zephyr.signed.bin` | The image `fck_flash()` writes, at `FCK_BSP_NRF_SLOT0` |
| `build-fck-nrf/mcuboot/zephyr/zephyr.hex` and `build-fck-nrf/fck-nrf/zephyr/zephyr.signed.hex` | MCUboot and the image, for SWD |

**The bootloader** is MCUboot with one slot and no key (`sysbuild.conf`, `sysbuild/mcuboot.conf`, `pm_static.yml`):

| | |
|---|---|
| MCUboot | 0x0 to 0x7C00, the 31 KB the nRF54L15 can close. It closes its own region before it starts the image |
| The image | header at 0xE000, code at 0xE800, up to 0x165000 |
| How an image is taken | by its SHA-256 alone: "signed" is imgtool's word, and the file carries no signature. Anyone builds one |
| How it is written | through MCUboot's serial recovery, for 3 s after a reset, and by nothing else. MCUboot itself changes over SWD only |
| How the Kode tells it | it answers SMP's echo |
| The factory's seal | `UICR.BOOTCONF` (0x00FFD080) = 0x001F200D: the nRF closes MCUboot's 31 KB itself at every reset, before anything runs |

**The seal is the factory's, and `west flash` does not write it.** Without it MCUboot still closes its own region before it starts the image (`CONFIG_NCS_MCUBOOT_DISABLE_SELF_RWX`), but the region is open to SWD, and to MCUboot itself while it runs. Measured on a sealed module (02-12-2026): a write over SWD into 0x0-0x7C00 changes nothing, the rest of the RRAM takes it, and the image starts 3.56 s after a reset. A module written by hand is sealed the same way: 0x001F200D written at 0x00FFD080 through the RRAMC (`CONFIG`, at 0x5004B500, set to 1 for the write), after an ERASEALL and before the reset. Only an ERASEALL opens it again.

The image carries where it was linked in a tag, `FCKMAP` (twelve bytes: the magic `46 43 4B 4D 41 50 00 01` and the address, 0x0000E800), and prints it as `map=`. `fck_flash()` refuses an image whose tag names another address, since MCUboot checks a hash and not a map, and such an image would start and hang.

An nRF may carry another MCUboot (two slots, or one slot at 0x10000), which takes only an image signed with Nordic's public development key (ED25519 over SHA-512) and so does not take this one. `fck_flash()` asks which MCUboot answers before it uploads a byte, and refuses an image that one would not boot.
