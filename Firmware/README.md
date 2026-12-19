# Pump module firmware

How the firmware runs, and the lookup pages, are in [docs/home.md](docs/home.md).

# Getting Started

Burn the fuses. This does not upload the image.

```text
pio run -e fuses_bootloader -t fuses
```

Upload the image over ISP.

```text
pio run -e Upload_ISP -t upload
```

Desktop tests, with no board attached:

```text
pio test -e native
```
