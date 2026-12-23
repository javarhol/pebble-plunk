# Plunk

A Pebble watch face where a pebble drops into still water once a minute, and the ripples tell the time. The hour is never drawn as a shape: the rings run straight through it and get thicker inside.

![Plunk on the Core 2 Duo emulator](screenshots/flint.png)

- **Hour:** the big numeral. 12 or 24 hour, following the watch.
- **Minute:** the number on the black pebble, which also sits where a minute hand would point.
- **Date:** the white stone opposite.
- **Steps:** the white stone's rim, which fills clockwise as you near your goal.

The minute number, date and steps can each be turned off, and you can set the step goal and a dark background, in the face's settings in the Pebble app. With the minute number off, flick your wrist to see the minute.

## Install

Open `plunk.pbw` on your phone with the Pebble app.

## Build

```
uv tool install pebble-tool
pebble sdk install latest
pebble build
```

Targets: `flint` (Core 2 Duo) and `diorite` (Pebble 2). `tools/make_glyphs.py` redraws the hour digits. The settings page uses [Clay](https://github.com/pebble/clay) (MIT), vendored in `src/pkjs/vendor`.
