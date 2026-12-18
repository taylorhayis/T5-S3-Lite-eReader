# T5-S3 Lite eReader

## CORE FEATURES

**1. Insanely fine backlight control**

The light is 0 to 100. 0 is off. 1 is the first step that actually lights (PWM duty 2 out of 255), 2 is duty 3, and 100 is duty 101. Hold BOOT to toggle it. Reading in the pitch dark with only the slightest backlight is possible.

**2. Deepest sleep**

The device sleeps for 36 hours and comes straight back to the book. Tap RST to wake during that window. After 36 hours it redraws the screen, the charging chip disconnects the battery, and a hold of the power button turns it on. Expect years of standby.

**3. Wifi sync**

Jump on your fav Anna's Archive replacement (RIP Anna) on your iPhone, and then sync the EPUB to your reader via the Wi-Fi network created by your e-reader. No cables needed.

**4. Bigass buttons**

A 4" screen is small, and I've made the UI elements as large as possible.

Firmware for a [LilyGo T5 E-Paper S3 Pro Lite](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO): ESP32-S3, 960×540 16-gray panel, GT911 touch, warm front light, and a microSD card. The screen is used in portrait, 540×960.

This is a personal English reader, version 1.0.3. The UI, the home screen, and the power behavior are tuned for that one board. It is not a LilyGo product, and it is not the CrossPoint project.

Build target: `t5s3-pro`.

The photos below are this firmware on the Lite.

## Home

<img src="docs/README_img/home.png" width="320" alt="Home screen. A Now Reading card for Golden Son sits above Browse Files, Recent Books, Notes, and Settings.">

The top row is the clock, the front light, and the battery. Tap the sun to change the light. The card is 0 to 100, with − and + on either side of the slider for one step at a time. Hold BOOT anywhere to turn the light off or on without moving the slider.

**Now Reading** shows the cover, title, author, page, a progress bar, the percent through the book, and the chapter. **Continue Reading** opens it.

Under that are four tiles:

- **Browse Files** — books on the card. Tap a file to open it, rename it, or delete it.
- **Recent Books** — how many are still in progress.
- **Notes** — plain text files in `/Notes`.
- **Settings** — backlight, Wi-Fi, and the rest.

## Reading

<img src="docs/README_img/reading.png" width="320" alt="A page of Golden Son. The footer shows chapter 29, Old Man's Wrath, and 59 percent.">

The page is the text. The footer is the chapter title and the percent through the book. There is no top bar.

Tap the left third for the previous page and the right third for the next. Tap the middle to open the settings card.

### Reading settings

<img src="docs/README_img/reader-settings.png" width="320" alt="Reading settings over the page. Tabs run down the left, with the setting cards on the right.">

A tap in the middle of the page opens this card. It starts on **Book**. Five tabs:

- **Book** — backlight, select chapter, go to a percent, save the page as a note, and sleep.
- **Screen** — display mode (Quality, Standard, Fast), orientation, anti-alias.
- **Fonts** — the reader font, the system font, and the size. The two fonts are chosen separately, from the faces on the card.
- **Layout** — line spacing, margin, alignment, and extra space between paragraphs.
- **Render** — hyphenation, the book's own styles, and whether images are drawn, replaced with a placeholder, or skipped.

### Chapters

<img src="docs/README_img/chapters.png" width="320" alt="Select Chapter, page 4 of 6, with chapter titles and Page Up and Page Down.">

**Select Chapter** is a paged list. The corner shows which page of the list you are on. **Page Up** and **Page Down** move through it.

## Settings

<img src="docs/README_img/settings-power.png" width="320" alt="Settings, Power selected. Time to Sleep is 10 minutes, Confirm Off is off, Resume on Boot is on, and the battery reads 76 percent, Good.">

A rail on the left, one card per setting on the right. The value is a pill. On is filled in.

- **Power** — time to sleep (1, 5, 10, 15, or 30 minutes), confirm before power off, resume the book on boot, and the battery. The battery pill is the percent, then Good (60% and up), Fair (30% and up), or Low.
- **Display** — hide the clock, flip the UI for the other hand, the reader status bar, and language.
- **Library** — show hidden files, drop a finished book from Recent Books, and move a finished EPUB into `/Read`.
- **Network** — saved Wi-Fi, file transfer, KOReader sync, and OPDS. File transfer asks you to join a network, connect to Calibre, or start a hotspot. The radio stays off until you open one of these.
- **System** — set the clock and the time zone, clear the reading cache, check for an update, or install a `.bin` from the card.

## What it reads

EPUB, TXT, Markdown, and XTC. Your place is kept.

Put books in `/` or `/Books` on the card. Settings, progress, and the cover cache live in `/.crosspoint/`. Fonts are `.cpfont` files under `/.fonts/`.

## Where it came from

The reading engine, settings, SD cache, and web transfer started in [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader). [T5S3-Reader](https://github.com/ShallowGreen123/T5S3-Reader) brought that firmware onto the LilyGo T5S3. This repo continues from that port and keeps only the Pro Lite.

The panel and the board files come from LilyGo's [T5S3 4.7 e-paper Pro](https://github.com/Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO) hardware repo. The original CrossPoint sources are MIT, copyright Dave Allie. See [LICENSE](LICENSE).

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

## Buttons

| Button | Short press | Hold |
| --- | --- | --- |
| BOOT | Up, or previous page | About 0.7 seconds toggles the backlight. It does not select a menu item |
| IO48 | Down, or next page | 3 seconds sleeps. The cover stays up, with a Wake up pill pointing at RST |
| HOME | Home. The on-screen key at the bottom middle | 3 seconds sleeps |
| PWR | The processor cannot see this button while the board is running | After the 36-hour sleep, hold about a second. That is the only way back on once the battery is disconnected |
| RST | During the first 36 hours of sleep, a tap wakes the reader and returns to the book. Also the hardware reset while the board is on | |

Sleep can also be chosen from the Book tab. For the first 36 hours the battery stays connected, so RST works and the book comes back immediately. When that window ends, the screen redraws: Wake up moves down to PWR, and a Deep Sleep pill appears in the middle. Then the battery is disconnected. Plugged into USB, the cut is refused and RST keeps working for another 36 hours.

Settings can swap the two side buttons.
