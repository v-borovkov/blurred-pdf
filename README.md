# Blurred PDF

> **Beta Notice (v0.6.0):** Blurred PDF is currently in active beta. Core viewing, Scroll / 1:1 / Fit page modes, freehand signing, and signed PDF export are functional, while layout refinements and additional annotation tools are still evolving.


> **Note:** Blurred PDF is currently in **alpha**. While core features and automated tests are in place, please report any compositor-specific quirks or edge cases via GitHub Issues.

Hardware-accelerated frosted superellipse PDF viewer and interactive signature tool for the **Blurred Desktop Suite** on Wayfire/Wayland.

## Features
- **Continuous Fit-to-Width & 1:1 Page Modes:** Smoothly scroll multi-page PDFs stacked vertically at window width, or switch to single-page mode, with `Ctrl + Mousewheel` zoom.
- **Interactive Signature Pad (`Sign PDF`):** Draw your signature in Black, Blue, or Red ink on a Cairo pad, place it onto any PDF page, drag it freely into position, resize it, and **Export Signed** PDFs cleanly.
- **Live Theme Sync:** Adapts sculpted concave header and accent borders live from `~/.config/blurred/theme.ini`.

## Build & Install
```bash
make
sudo make install
```
