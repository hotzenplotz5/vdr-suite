# LIVE-PERF synthetic MPEG-TS fixtures

These original synthetic solid-color streams are intentionally tiny, so regression tests
do not have to run video encoders on slow hosts.

| Fixture | Source | Git blob SHA |
| --- | --- | --- |
| live-progressive-720p50.mpegts | 1280x720 H.264 High 3.2 progressive 50 fps, stereo AAC | 4ec9fcc637b93238121505857ca2d787091ccf33 |
| live-interlaced-1080i50.mpegts | 1920x1080 H.264 High 4.1 interlaced, 50 fields/s | 5c4bc348caf03e218ccc40233103690909755af1 |
| live-mpeg2.mpegts | 160x128 MPEG-2 Main | 9b02c5f6100b5dd988bbd049171354ab1b30b733 |
| live-hevc.mpegts | 160x128 HEVC Main | 99924cbe80a7433685271ee53b986d9b80c611b5 |

The existing hbbtv-progressive-h264.mpegts supplies the 1080p50 case.
Tests send original bytes through one UNIX socket, execute the real prefix probe,
and verify that the same descriptor delivers every byte to the worker seam.
A second real FFmpeg test uses the selected 720p50 command, checks the idle
read timeout and probes/decodes the resulting H.264/AAC fMP4.

Reproduction with FFmpeg (versions may produce different bytes):

```sh
ffmpeg -v error -y -f lavfi -i color=c=black:size=1280x720:rate=50 \
  -f lavfi -i anullsrc=r=48000:cl=stereo -t 0.1 -threads 1 \
  -c:v libx264 -preset veryfast -profile:v high -level:v 3.2 \
  -pix_fmt yuv420p -g 50 -bsf:v filter_units=remove_types=6 \
  -c:a aac -b:a 64k -f mpegts live-progressive-720p50.mpegts
ffmpeg -v error -y -f lavfi -i color=c=red:size=1920x1080:rate=25 \
  -t 0.08 -threads 1 -c:v libx264 -preset veryfast -profile:v high \
  -level:v 4.1 -pix_fmt yuv420p -flags +ilme+ildct -x264-params tff=1 \
  -an -f mpegts live-interlaced-1080i50.mpegts
ffmpeg -v error -y -f lavfi -i color=c=black:size=160x128:rate=25 \
  -t 0.12 -threads 1 -c:v mpeg2video -an -f mpegts live-mpeg2.mpegts
ffmpeg -v error -y -f lavfi -i color=c=black:size=160x128:rate=25 \
  -t 0.12 -threads 1 -c:v libx265 -preset ultrafast \
  -x265-params 'pools=none:frame-threads=1:log-level=error' \
  -bsf:v 'filter_units=remove_types=39|40' -an -f mpegts live-hevc.mpegts
```

This is hardware-independent initial format selection and timeout evidence only.
Actual browser playback and in-stream format changes require real Live-TV acceptance.
