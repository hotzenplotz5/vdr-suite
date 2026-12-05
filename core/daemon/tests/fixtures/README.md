# Synthetic HbbTV media fixture

The 2444-byte MPEG-TS fixture is an original synthetic red frame sequence
(1920x1080, 50 fps, H.264 High level 4.2, progressive, yuv420p).
It intentionally contains only video: the runtime test verifies AAC
normalization separately through the selected FFmpeg arguments.
The fixture is not a recording or third-party media.

Reproduction command (FFmpeg/libx264 versions may affect bytes):

```sh
ffmpeg -v error -y -f lavfi -i color=c=red:size=1920x1080:rate=50 \
  -t 0.08 -threads 1 -c:v libx264 -preset veryfast -profile:v high \
  -level:v 4.2 -pix_fmt yuv420p -g 50 -an -f mpegts \
  hbbtv-progressive-h264.mpegts
```

The runtime test reads the fixed fixture, sends it through a single Unix
socket, executes real ffprobe on the peeked prefix, and verifies that the
worker receives every original byte. No video encoder is required.
