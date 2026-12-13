# Image menu animation

`greycat67.gif` is the original user-supplied GreyCat animation. Its 11 frames
loop in 460 ms, using the original 40/50 ms frame durations.

Regenerate the firmware bitmap header from the repository root (requires Pillow):

```powershell
python firmware/oled/image_to_bitmap.py firmware/oled/assets/greycat67.gif firmware/oled/menu_image.h
```

The converter composes GIF frames and transparency onto black, scales each
frame proportionally onto a 64x64 canvas, then applies the user's selected
high-contrast style: solid bright features and a one-pixel silhouette outline,
without dithering. The source GIF is retained unchanged. The generated header
includes its SHA-256 and contains 5,632 bytes of frame pixels plus timing data.
Pillow and a GIF decoder are not needed on the badge or for normal C builds.

The Image menu loops the preconverted frames using elapsed time. Delayed updates
skip to the current frame rather than accumulating timing drift. Frames are
centred in portrait and landscape. Selecting Image again restarts at frame zero;
B returns to the list and MODE leaves Menu. The OLED's physical refresh rate
can limit which frames are actually visible during slow transfers.
