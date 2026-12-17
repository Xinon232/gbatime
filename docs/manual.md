# gbatime 40.0

## Instruction manual

gbatime turns the Game Boy Advance into an alarm clock. It shows the time
in big digits, rings up to ten alarms every day, and has a stopwatch and a
countdown. An alarm plays an `.mp3` or `.gac` file from the SD card of a
SuperCard SD, EZ-Flash Omega or EverDrive GBA, or one of two built-in
pieces of wake-up music (*Motivation*, the default, and *Morning*).
Ringing, A stops it and B snoozes it. L+R locks the keys while the screen
keeps showing the time.

## Quickstart

1. **Copy** `gbatime.gba` anywhere on the SD card, and the sounds you want
   to wake up to (`.mp3`, or gbamp3's `.gac`) anywhere too.
2. **Start** `gbatime.gba`. Set the time first: Up / Down change the hours,
   Right moves to the minutes, A confirms. (A flashcart with its own clock:
   gbatime finds it and takes the time from it, see *The time*.)
3. **Add an alarm**: on *+ New alarm*, press A, set its time, A. It is on.
4. **Pick its sound**: select the alarm and press START (or hold A for
   1 second), choose *Sound*. The list ends with *Import sounds...*: choose
   a file on the card, gbatime copies it into the folder `gbatime`, and
   it is in the list. A picks it.
5. **Leave the GBA on.** Without a flashcart clock, gbatime forgets the
   time when you turn the GBA off. Use L+R to lock it on the nightstand.

## The time

gbatime counts the time with the GBA's own crystal, which keeps running
while gbatime waits between screen refreshes. That is why the screen stays
on and gbatime never uses the GBA's sleep mode: in sleep, the time would
stop.

- **At start** gbatime asks for the time (*What time is it?*). Up / Down
  change the selected part, Left / Right move between hours and minutes
  (and am / pm in the 12-hour format), A confirms. The seconds start at 0.
- **Later**: SELECT, *Set time* (the first row of Settings).
- **Clock correction** (Settings, General): every GBA's crystal is a little
  fast or slow. If your clock gains or loses time, set how many seconds a
  day it is off (-60 to +60). Example: it is 4 seconds slow after one day,
  choose +4.
  It is only in Settings while *Real-time clock* is Off: with the cart's
  clock, the time is always taken from it, so no correction is needed.

### Flashcarts with a clock

Some flashcarts have their own battery-backed clock, like the Pokémon game
paks (on some it must be switched on in the cart's own menu, for example
the EverDrive GBA's or the EZ-Flash Omega's RTC option).

- **The first start** looks for that clock once. When it answers with a
  time, *Real-time clock* (Settings, General) turns **On** by itself.
- **On**: the time comes from the cart's clock at every start and again
  every 30 seconds while gbatime runs, so it never drifts. gbatime does not
  ask for it: *Set time* and *Clock correction* are not in Settings then.
  The time and the date are set in the flashcart's menu only; gbatime never
  changes the cart's clock.
- **Another flashcart without a clock** (or with its clock switched off):
  when *Real-time clock* is On but no clock answers at the start, gbatime
  says so, turns it **Off** and asks for the time. On a cart with a clock
  again, turn it On in Settings, General.
- **A clock that was never set** (or whose battery is empty): gbatime says
  so at the first start and stays Off. Set the clock in the flashcart's
  menu, then turn *Real-time clock* On.
- **Turning it On** in Settings reads the clock at once and says what it
  found; when no clock answers, it stays Off. **Off**: the time is asked at
  every start again, and *Set time* is back. Use this after moving the SD
  card to a flashcart with (or without) a clock.
- The SuperCard has no clock: there gbatime never touches the clock port.

```screens
01-set-time Setting the time at start
17-set-time-12h The same in the 12-hour format
07-set-time-again Set time in Settings
```

## The clock

The clock shows the time with the seconds, the next alarm ("Next alarm
7:00, in 8 h 12 min", or "Snoozed until 7:09"), and below the alarms, sorted
by their time. Each alarm shows its sound and a switch: blue is on, grey is
off. A running countdown or stopwatch is shown at the top right.
The digits are drawn in the SuperFW font (the font of the menus,
enlarged); Settings, Display, *Clock font* switches to Inter.

| Key | What it does |
|---|---|
| Up / Down | choose an alarm (past the last, back to the first) |
| A | turn the alarm on or off; on *+ New alarm*: a new alarm |
| A held 1 s | edit the alarm (time, on / off, sound, delete) |
| START | edit the alarm (the same as A held 1 s); on *+ New alarm*: a new alarm |
| SELECT | Settings (also from the stopwatch and the countdown) |
| L / R | stopwatch / countdown |
| L+R | lock |

```screens
02-clock The clock with four alarms
19-snoozed-12h Snoozed, 12-hour format
03-alarm Holding A on an alarm
```

### Alarms

- Up to **10 alarms**. Each one is **on or off** and rings **every day** at
  its time (the GBA does not know the date, so there are no weekdays).
- **+ New alarm**: A, set the time, A. The new alarm is on and plays
  *Motivation*.
- **Edit** (hold A 1 s on an alarm): *Time*, *Alarm: On / Off*, *Sound*,
  *Delete alarm* (asks first). B goes back and saves.
- **Sound**: the list shows the two built-in pieces of music first,
  *Motivation* (the default) and *Morning* (no card needed), then, after a
  line, the files in the folder `gbatime`, and after another line
  *Import sounds...*, which copies a file from the card into `gbatime`
  (see *Importing sounds*).
  A picks a sound: the tick moves to it and the list stays open. A on
  the sound with the tick plays it, so you hear what it sounds like; A
  again stops it. START plays any selected sound the same way. B goes
  back with the sound picked.
- Alarms and settings are saved on the SD card in `gbatime/GBATIME.SYS`.

```screens
04-sound Choosing a sound (A on the ticked one listens, B goes back)
```

### When an alarm rings

The screen shows the time and the alarm, the bar at the top blinks, and the
sound plays in a loop.

- **A**: stop.
- **B**: snooze for 2, 5 or 10 minutes (Settings: *Snooze*, 5 by default).
- **Nobody answers**: after 5 minutes the alarm stops by itself and
  **Missed alarm** stays on the screen until you press A.
- An alarm rings from every screen: the clock, the menus, the stopwatch,
  the countdown, an import, and while locked (afterwards the lock is back).
- If an alarm's file is missing or cannot be played, *Motivation* plays
  instead, so an alarm is always heard.

```screens
15-ring An alarm ringing
18-ring-12h The same in the 12-hour format
16-missed After 5 minutes without an answer
```

## Stopwatch and countdown

L and R switch between **Stopwatch**, **Clock** and **Countdown** (the bar at
the bottom shows where you are). Holding **B for 1 second** goes back to the
clock from anywhere. Both keep running in the background; the current time
is at the top right. SELECT opens the Settings from here too.

- **Stopwatch**: A starts. While it runs, A takes a **lap** (the time at
  that moment) and B stops; A goes on again. The last **3 laps** are shown
  under the time, the newest in black: a 4th lap takes the place of the
  1st, a 5th the place of the 2nd, and so on. B while stopped resets the
  time and the laps. Hundredths of a second are shown.
- **Countdown**: while it is not running, Left / Right choose hours,
  minutes or seconds and Up / Down set them. A starts and pauses, B resets
  to the time you set. At 0 it rings with its own sound (Settings:
  *Countdown sound*); A stops it. gbatime remembers the last countdown time.

```screens
11-stopwatch Stopwatch
12-countdown Countdown, being set
13-countdown-running Countdown running
```

## Lock

**L+R** locks gbatime, on the clock, the stopwatch, the countdown and in
Settings and its lists too (unlocking goes back to where you were): all keys do nothing, except **START held for
1 second**, which unlocks. Alarms and the countdown still ring while
locked; A or B work then as usual, and the lock comes back afterwards.

**Night mode:** unlock with **SELECT held for 1 second** instead and the
screens turn dark (light text on black; each colour's lightness inverted,
its hue kept). It is saved and stays after a restart; unlocking with START
turns it off. The lock screen keeps its own look.

What the locked screen looks like is chosen in Settings, Display, **Lock
screen**:

| Design | |
|---|---|
| Clock light (default) | black on white, like the rest of gbatime: the time, the next alarm, a running countdown or stopwatch |
| Clock dark | the same in light grey on dark grey |
| Analog clock light | a clock face with hands, black on white; the next alarm is the short orange hand, the seconds the thin red one |
| Analog clock dark | the same in light grey on dark grey |
| Big clock light | the hours above the minutes, as large as the screen allows, black on white; at the side the seconds with a bar filling up each minute, the next alarm and a countdown |
| Big clock dark | the same in light grey on dark grey |
| Black | an all-black screen, for the night; any key shows the time in dim grey for 5 seconds. Alarms ring and light the screen as usual |

Every design but Black shows the **seconds** (Black too while it shows the time); Settings, Display, *Display seconds:
Off* hides them on all of them at once.

```screens
39-lock-choice Settings, Display, Lock screen
30-lock-clock-light Clock light (the default)
31-lock-clock-dark Clock dark
32-lock-analog-light Analog clock light
33-lock-analog-dark Analog clock dark
34-lock-big-light Big clock light
35-lock-big-dark Big clock dark
36-lock-black Black, after a key (otherwise all black)
38-lock-inter Clock light with the Inter clock font
```

## Importing sounds

*Import sounds...*, the last row of every sound list (an alarm's *Sound*,
Settings, Alarms, *Countdown sound*), opens the SD card from its root:
folders and `.mp3` / `.gac` files. A opens a folder, B goes back up (at
the root: back to the sound list, where the new file now is). A on a file **copies** it into the folder `gbatime`; if a file of
that name is there already, gbatime asks whether to replace it. The
original file stays where it was.

- **MP3**: any bitrate, mono or stereo (played in mono).
- **GAC**: files made by gbamp3's converter (32768 or 44151 Hz).
- Short sounds are fine: they loop.

```screens
10-import The import browser
20-imported Imported
```

## Settings

SELECT on the clock. Settings are in pages, like gbaplanner's: A opens a
page (the rows with `>`), B goes back. In a list of choices A ticks one
and the list stays open; B goes back.

| Setting | |
|---|---|
| Set time | the time of day (only while *Real-time clock* is Off) |
| **General** | |
| Real-time clock | Off or On: the time from the flashcart's own clock (see *Flashcarts with a clock*). Found at the first start: On |
| Time format | 18:56 (24 hours, default) or 6:56 pm (12 hours) |
| Clock correction | -60 to +60 seconds a day (default 0); only while *Real-time clock* is Off. Changing it does not make a running stopwatch or countdown jump |
| **Alarms** | |
| Snooze | 2, 5 (default) or 10 minutes |
| Volume boost | Off, +3, +6 (default) or +9 dB: louder alarms, with a soft limiter so they do not crackle. Changed right on the row: A, or Left / Right |
| Countdown sound | the sound when the countdown ends |
| **Display** | |
| Clock font | the big digits: SuperFW (the font of the menus, enlarged; default) or Inter: on the clock, the lock screens, the stopwatch, the countdown and when setting a time |
| Lock screen | the design of the locked screen (see *Lock*) |
| Display seconds | On (default) or Off: the seconds on all lock screens |
| Timer text size | how big the next alarm and a running countdown or stopwatch show: Small (the default), Medium or Big, the same three sizes as gbavideo's subtitles. On the clock the countdown or stopwatch is at the top (Small beside the title, Medium and Big in place of it) and the next alarm under the time; on every lock screen both are the lines under the time. A line too long for its size is shown a size smaller |
| Credits | version, license and source, controls, the parts made by others |

```screens
05-settings Settings
05b-general General
06-time-format Time format
21-settings-alarms Alarms
22-settings-display Display
23-clock-inter The clock with the Inter clock font
08-about Credits
09-controls Controls
```

## Without an SD card

gbatime also works without a card (or when the card cannot be read): it
says so at start, the alarms play the built-in music, and nothing is saved.

## About / licence

gbatime 40.0 by halimj (halimj.itch.io), GPL-3.0-or-later (with an additional
permission for the Helix MP3 decoder). The SD card drivers are gbaSD's
(SuperCard SD, EZ-Flash Omega, EverDrive GBA). The MP3 decoder is the Helix
MP3 decoder (RealNetworks Public Source License). The clock's digits are
drawn from the Inter font (SIL Open Font License 1.1). The built-in
music (the sounds *Morning* and *Motivation*) is "Good Morning" by Cakeflaps @ You're Perfect Studio and
"Motivation To Wake Up" by Alex McCulloch / Pro Sensory (both
OpenGameArt.org, CC0). Arabic letters use the Ghoulam font by Imad AlFil
(mloukhiyye.itch.io, CC BY 4.0). Source code:
github.com/Xinon232/gbatime. No warranty. The full credits are in
`NOTICES.md`.
