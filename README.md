# T5-S3 Lite eReader

Firmware for a [LilyGo T5 E-Paper S3 Pro Lite](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO): ESP32-S3, 960×540 16-gray panel, GT911 touch, warm front light, and a microSD card. The screen is used in portrait, 540×960.

This is a personal English reader. The UI, the home screen, and the power behavior are tuned for that one board. It is not a LilyGo product, and it is not the CrossPoint project.

Build target: `t5s3-pro`.

## What it does

- Reads EPUB, TXT, Markdown, and XTC, and keeps your place.
- Home screen is a large cover with the title and **Continue Reading** under it. The apps underneath are Browse Files, Recent Books, Notes, and Settings.
- Tap a file to open it, rename it, or delete it. File transfer is a button at the top of the file browser, not a home icon.
- Reader font and system font are chosen separately, from the same list of faces on the card.
- Front light is **Backlight** in Settings → Display, and the first item in the reading menu. Off through 10. The level applies immediately.
- Wi-Fi stays off until you ask for it. On File Transfer that means **Join Network** or **Create Hotspot**. Calibre, KOReader sync, OPDS, updates, and font download turn the radio on only while those screens are open, then power it down. While the radio is on, the header says **Wi-Fi**.
- Notes are plain text files in `/Notes`.

The rest of the reader is still there: chapters, bookmarks, margins, line spacing, orientation, refresh mode, sleep screen, and a web page for copying books onto the card.

## Where it came from

The reading engine, settings, SD cache, and web transfer started in [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader). [T5S3-Reader](https://github.com/ShallowGreen123/T5S3-Reader) brought that firmware onto the LilyGo T5S3 and the EPD47 board. This repo continues from that port and narrows it to the Pro Lite.

The panel and the board files come from LilyGo's [T5S3 4.7 e-paper Pro](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO) hardware repo. The original CrossPoint sources are MIT, copyright Dave Allie. See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Flash it

You need a USB-C data cable, a microSD card, Python 3, and PlatformIO Core 6.1.19.

```bash
python -m pip install platformio==6.1.19
pio run -e t5s3-pro -t upload
```

If the board does not show up, hold BOOT, tap RESET, release BOOT, and run the upload again.

```bash
pio device monitor -b 115200
```

Do not install the CrossPoint image from LILYGO Spark. That is a different firmware.

Put books in `/` or `/Books` on the card. The firmware keeps settings, progress, and cover cache in `/.crosspoint/`. Fonts are `.cpfont` files under `/.fonts/`.

## Buttons

| Button | Short press | Long press |
| --- | --- | --- |
| BOOT | Up, or previous page | Select. In a book, opens the reading menu |
| IO48 | Down, or next page | Power off |
| HOME | Home | |
| PWR | Turns the board on. The firmware does not read it while running | |
| RST | Hardware reset | |

Settings can swap the two side buttons.

## Still to prove on the hardware

The `t5s3-pro` firmware builds. The front light, the panel refresh, and sleep current still have to be checked on the actual Lite. The EPD47 target still compiles, but this README is about the Lite.
