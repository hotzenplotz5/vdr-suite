#!/usr/bin/env python3
"""Optional local Chromium PCM regression. No repository CI gate or host install.

Requires Python Playwright, Chromium and ffmpeg with the standard WAV, FLAC,
MP3, Opus and AAC encoders. Runs offline with generated 100 ms fixtures.
"""
import argparse
import base64
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import wave

from playwright.sync_api import sync_playwright


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--chromium", default=shutil.which("chromium"))
    parser.add_argument("--no-sandbox", action="store_true",
                        help="Only for an isolated disposable test environment")
    args = parser.parse_args()
    if not args.chromium:
        parser.error("Provide the installed Chromium executable")
    if not shutil.which("ffmpeg"):
        parser.error("ffmpeg is required for generating the local fixtures")
    music = (Path(__file__).resolve().parents[1] / "modules/music.js").read_text(
        encoding="utf-8")
    # Execute the actual production audio helpers, not a copy or mocked clock.
    helper = music[music.index("  'use strict';"):
                   music.index("  function mount(host,options) {")]
    codecs = {"wav": None, "flac": "flac", "mp3": "libmp3lame",
              "opus": "libopus", "m4a": "aac"}
    payloads = {codec: [] for codec in codecs}
    with tempfile.TemporaryDirectory(prefix="suite-gapless-") as directory:
        root = Path(directory)
        for index, value in enumerate((8192, 16384)):
            source = root / f"track{index}.wav"
            with wave.open(str(source), "wb") as file:
                file.setnchannels(1)
                file.setsampwidth(2)
                file.setframerate(48000)
                file.writeframes(struct.pack("<h", value) * 4800)
            for extension, encoder in codecs.items():
                target = root / f"track{index}.{extension}"
                if encoder:
                    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error",
                                    "-y", "-i", str(source), "-c:a", encoder,
                                    str(target)], check=True, timeout=30)
                payloads[extension].append(
                    base64.b64encode(target.read_bytes()).decode("ascii"))

        html = ("<!doctype html><meta charset='utf-8'><pre id='result'>PENDING</pre>"
                "<script>(function(global){\n" + helper + "\nconst files=" +
                json.dumps(payloads) + ";\n" + """
async function test(type) {
  const context = new OfflineAudioContext(1, 20000, 48000);
  const controller = new AbortController();
  const decoded = [];
  for (const payload of files[type]) {
    const bytes = Uint8Array.from(atob(payload), c => c.charCodeAt(0));
    const url = URL.createObjectURL(new Blob([bytes], {type:'audio/'+type}));
    try {
      decoded.push(await decodeBounded(context, url,
        {byteLength:String(bytes.length)}, {durationMs:100}, controller.signal));
    } finally { URL.revokeObjectURL(url); }
  }
  if (decoded.some(b => b.length !== 4800 || b.sampleRate !== 48000))
    throw Error(type + ': decoder padding/priming mismatch: ' +
      decoded.map(b => b.length));
  const engine = createGaplessTransport(context, () => {}, () => {});
  engine.setVolume(0.5); engine.setMode('track');
  engine.start({buffer:decoded[0], replayGain:{
    trackGainMilliDb:-6000, trackPeakMillionths:1000000}});
  if (!engine.stage({buffer:decoded[1], replayGain:{
    trackGainMilliDb:0, trackPeakMillionths:1000000}}))
    throw Error(type + ': stage failed');
  const pcm = (await context.startRendering()).getChannelData(0);
  const start = 1680, boundary = 6480, end = 11280;
  const first = decoded[0].getChannelData(0), second = decoded[1].getChannelData(0);
  let maxError = 0, unexpectedFrames = 0;
  // Compare to decoder output rather than assuming a particular lossy
  // codec's PCM or integer-to-float scaling. Require exact frame placement.
  for (let i=0; i<pcm.length; ++i) {
    const expected = i<start || i>=end ? 0 : i<boundary
      ? first[i-start]*Math.pow(10,-0.3)*0.5 : second[i-boundary]*0.999*0.5;
    const error = Math.abs(pcm[i]-expected);
    maxError = Math.max(maxError,error);
    if (error>1e-6) ++unexpectedFrames;
  }
  engine.dispose();
  if (unexpectedFrames) throw Error(type + ': ' + unexpectedFrames +
    ' misplaced/incorrect samples, max error ' + maxError);
  return {type, decodedFrames:decoded.map(b=>b.length), transitionFrame:boundary,
    renderedFrames:pcm.length, unexpectedFrames, maxError};
}
(async()=>{
  try {
    const results=[];
    for(const type of Object.keys(files)) results.push(await test(type));
    document.querySelector('#result').textContent='PASS '+JSON.stringify(results);
  } catch(e) { document.querySelector('#result').textContent='FAIL '+e.stack; }
})();
})(window);</script>""")
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(
                executable_path=args.chromium, headless=True,
                chromium_sandbox=not args.no_sandbox,
                args=["--disable-dev-shm-usage",
                      "--autoplay-policy=no-user-gesture-required"])
            try:
                print("Chromium", browser.version)
                page = browser.new_page()
                page.set_content(html, wait_until="domcontentloaded", timeout=10000)
                page.wait_for_function(
                    "document.querySelector('#result').textContent !== 'PENDING'",
                    timeout=30000)
                result = page.locator("#result").inner_text()
                print(result)
                if not result.startswith("PASS "):
                    raise SystemExit(1)
            finally:
                browser.close()


if __name__ == "__main__":
    main()
