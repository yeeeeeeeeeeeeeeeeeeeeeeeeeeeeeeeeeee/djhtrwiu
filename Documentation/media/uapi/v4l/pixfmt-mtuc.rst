.. -*- coding: utf-8; mode: rst -*-

.. _V4L2-PIX-FMT-MTISP_U12:

*******************************
V4L2_PIX_FMT_MTISP_U12 ('MTUC')
*******************************

12-bit Unpacked Bayer formats.


Description
===========

The four pixel formats are used by Mediatek ISP.
This is a unpacked format with a depth of 12 bits per pixel.
The least significant byte is stored at lower memory addresses (little-endian).
The RGB byte order follows raw sRGB / Bayer format from sensor.
Below is an example of conventional RGB byte order BGGR.

**Byte Order.**
Each cell is one byte.

.. flat-table::
    :header-rows:  0
    :stub-columns: 0

    * - start + 0:
      - B\ :sub:`00low bits 7--0`
      - B\ :sub:`00high bits 11--8`\ (bits 3--0)
      - G\ :sub:`01low bits 7--0`
      - G\ :sub:`01high bits 11--8`\ (bits 3--0)
      - B\ :sub:`02low bits 7--0`
      - B\ :sub:`02high bits 11--8`\ (bits 3--0)
      - G\ :sub:`03low bits 7--0`
      - G\ :sub:`03high bits 11--8`\ (bits 3--0)
    * - start + 8:
      - G\ :sub:`10low bits 7--0`
      - G\ :sub:`10high bits 11--8`\ (bits 3--0)
      - R\ :sub:`11low bits 7--0`
      - R\ :sub:`11high bits 11--8`\ (bits 3--0)
      - G\ :sub:`12low bits 7--0`
      - G\ :sub:`12high bits 11--8`\ (bits 3--0)
      - R\ :sub:`13low bits 7--0`
      - R\ :sub:`13high bits 11--8`\ (bits 3--0)
    * - start + 16:
      - B\ :sub:`20low bits 7--0`
      - B\ :sub:`20high bits 11--8`\ (bits 3--0)
      - G\ :sub:`21low bits 7--0`
      - G\ :sub:`21high bits 11--8`\ (bits 3--0)
      - B\ :sub:`22low bits 7--0`
      - B\ :sub:`22high bits 11--8`\ (bits 3--0)
      - G\ :sub:`23low bits 7--0`
      - G\ :sub:`23high bits 11--8`\ (bits 3--0)
    * - start + 24:
      - G\ :sub:`30low bits 7--0`
      - G\ :sub:`30high bits 11--8`\ (bits 3--0)
      - R\ :sub:`31low bits 7--0`
      - R\ :sub:`31high bits 11--8`\ (bits 3--0)
      - G\ :sub:`32low bits 7--0`
      - G\ :sub:`32high bits 11--8`\ (bits 3--0)
      - R\ :sub:`33low bits 7--0`
      - R\ :sub:`33high bits 11--8`\ (bits 3--0)
