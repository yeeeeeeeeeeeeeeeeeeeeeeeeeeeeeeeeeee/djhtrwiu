.. -*- coding: utf-8; mode: rst -*-

.. _V4L2-PIX-FMT-MTISP_B8:

*******************************
V4L2_PIX_FMT_MTISP_B8 ('MTB8')
*******************************

8-bit Packed Bayer formats.


Description
===========

The four pixel formats are used by Mediatek ISP.
This is a packed format, meaning all the data for a pixel lie
next to each other in memory, with a depth of 8 bits per pixel.
Each sample is stored in a byte.
The least significant byte is stored at lower memory addresses (little-endian).
The RGB byte order follows raw sRGB / Bayer format from sensor.
Below is an example of conventional RGB byte order BGGR.

**Byte Order.**
Each cell is one byte.

.. flat-table::
    :header-rows:  0
    :stub-columns: 0

    * - start + 0:
      - B\ :sub:`00`
      - G\ :sub:`01`
      - B\ :sub:`02`
      - G\ :sub:`03`
    * - start + 4:
      - G\ :sub:`10`
      - R\ :sub:`11`
      - G\ :sub:`12`
      - R\ :sub:`13`
    * - start + 8:
      - B\ :sub:`20`
      - G\ :sub:`21`
      - B\ :sub:`22`
      - G\ :sub:`23`
    * - start + 12:
      - G\ :sub:`30`
      - R\ :sub:`31`
      - G\ :sub:`32`
      - R\ :sub:`33`