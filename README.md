# webos-gecko-ndl-decoder

Hardware video decoding for Gecko (Firefox ESR 153) on LG webOS TVs.

webOS exposes its video decoder only through LG's NDL DirectMedia library
(`libNDL_directmedia.so.1`): the caller pushes compressed access units in, the
firmware decodes them and draws the picture onto a hardware video plane behind
the application window. There is no way to get decoded frames back into the
process, and there is no V4L2/VA-API decoder on the device.

This project provides:

1. a portable C++ layer around NDL DirectMedia (dynamic loading, pipeline state
   machine, Annex-B handling, punch-through rectangle exchange), covered by host
   unit tests that run without a TV, and
2. a Gecko `PlatformDecoderModule` that plugs that layer into Firefox' media
   pipeline, plus the patches and the install script to drop it into an ESR 153
   source tree.

Status: the portable layer is built and tested on the host (see "Tests"); the
Gecko module compiles only inside a Gecko tree and has not been run in a browser
build yet; on-device checks are done with the standalone probe described below.
See "Open points" for what is still unverified.

## Repository layout

| Path | Content |
|---|---|
| `src/ndl_abi.h` | NDL DirectMedia ABI (API v2 types, callbacks, prototypes) |
| `src/ndl_api.{h,cpp}` | `dlopen`/`dlsym` binding, codec mapping, capability query (`libmedia-resource-calculator.so.1`; the TV returns 1 instead of 0 on success, so filled limits are accepted regardless of the return value) |
| `src/ndl_pipeline.{h,cpp}` | process-wide NDL pipeline state machine: init, load, feed with backpressure, flush, drain, app state, bounded failure handling, safe teardown while callbacks are in flight |
| `src/annexb.{h,cpp}` | avcC/hvcC parsing, AVCC to Annex-B conversion, access unit splitting, keyframe detection |
| `src/overlay_channel.{h,cpp}` | rectangle file protocol for the punch-through hole/area |
| `gecko/` | Gecko ESR 153 module (`WebOSNDLDecoderModule`, `WebOSNDLVideoDecoder`, `WebOSNDLVideoOverlay`), `moz.build`, pref defaults, integration patches |
| `gecko/patches/` | patches for `PDMFactory.cpp`, `StaticPrefList.yaml`, `dom/media/platforms/moz.build` (generated against ESR 153, verified with `git apply --check`) |
| `gecko/patches-adapter-webos-xdg-hole.patch` | experimental patch for the Firefox webOS adapter (`src/webos-xdg.c`) that clears the video rectangle to transparent in the flat-mode window copy |
| `tools/ndl-demo/` | standalone NDL probe (`ndl_demo`) to check the API assumptions on a TV without a browser |
| `tests/` | host tests and a scriptable fake `libNDL_directmedia.so.1` |
| `scripts/apply-to-gecko.sh` | copies the module into a Gecko tree and applies the patches |
| `docs/ndl-api.md` | NDL DirectMedia API reference, reverse-engineered semantics and open points |

## How it works

```
MediaFormatReader -> WebOSNDLVideoDecoder -> NdlVideoPipeline -> libNDL_directmedia.so.1
                        |                        |
                        |                        +-> NDL_DirectVideoPlay(AU, pts)  -> hardware decoder -> video plane
                        +-> transparent placeholder VideoData (RGBA 0, one shared surface)
```

* `WebOSNDLDecoderModule` advertises hardware decoding for codecs NDL can decode:
  `video/avc` is always supported (limited by the TV's media resource calculator
  when it reports limits, else by `media.webos.ndl.max-width` x `max-height`,
  3840x2160 by default), `video/hevc` when the calculator reports limits, VP9/AV1
  disabled. It stays inert when
  `libNDL_directmedia.so.1` is missing, when the prefs disable it, when
  `HardwareDecoderNotAllowed` is set or after repeated hardware failures, so
  `PDMFactory` falls back to the software decoder.
* `WebOSNDLVideoDecoder` asks Gecko for Annex-B input (`NeedsConversion()`),
  converts length-prefixed input anyway if it arrives, prepends parameter sets to
  keyframes, feeds each access unit into NDL and resolves `Decode()` with a
  fully transparent placeholder frame of the stream's display size. Gecko keeps
  its normal frame timing, layout and A/V sync; the real picture is the NDL video
  plane behind the window.
* Punch-through: the compositor has to keep the video rectangle transparent (or
  clear it in its window copy). Gecko's decoder API exposes no on-screen
  rectangle, so the two sides exchange it through two text files whose paths come
  from the environment:

  | Variable | Direction | Content |
  |---|---|---|
  | `WEBOS_NDL_HOLE` | decoder to compositor | `x y w h visible` - rectangle to keep transparent |
  | `WEBOS_NDL_AREA` | compositor to decoder | path to a file holding `x y w h visible`; if the file cannot be read the value is parsed as an inline `x,y,w,h` rectangle. Sets the rectangle for `NDL_DirectVideoSetArea` and wins over the default. A zero-size or `visible=0` rectangle hides the plane |
  | `WEBOS_XDG_SIZE` | environment | `WxH`, used as `0 0 W H` when nothing else is set |
  | `APPID` | environment | webOS application id passed to `NDL_DirectMediaInit` |

  Without a compositor side the area defaults to the whole application window.
  Strings are parsed as `x y w h [flag]` with `flag` being `0/1/true/false`; the
  decoder side writes the hole file, the adapter patch reads it every frame, and
  both sides only rewrite the file atomically (temp file plus rename).
* Audio stays with Gecko's FFmpeg decoder; NDL is used for video only.

Prefs added by patch `0002` (all under `#ifdef MOZ_WIDGET_GTK`, type
`RelaxedAtomic*`, mirrored): `media.webos.ndl.enabled`, `.force-software`,
`.debug`, `.pts-microseconds`, `.drop-threshold`, `.feed-wait-ms`,
`.load-wait-ms`, `.max-width`, `.max-height`, `.failed-count-threshold`.
`gecko/prefs/00-webos-ndl.js` lists them with comments and can be copied into a
runtime's `defaults/pref/`.

Environment variables read at runtime: `APPID`, `WEBOS_NDL_HOLE`,
`WEBOS_NDL_AREA`, `WEBOS_XDG_SIZE`, and `WEBOS_NDL_LIBRARY` (explicit library
path, useful for tests).

## Tests

The host tests build with any C++17 compiler on Linux and need no TV; a fake
`libNDL_directmedia.so.1` is compiled and loaded through the same `dlopen` path
the device uses.

```sh
make -C tests check
```

Covered: avcC/hvcC parsing, AVCC to Annex-B conversion, keyframe detection,
access unit splitting (H.264 including multi-slice pictures and parameter sets
between frames, HEVC), rectangle parsing and the file round trip, library loader
behaviour without a library, and the pipeline state machine (load, load-completed
timing, monotonic and unit-converted PTS, PTS restart after flush, refusal retry,
callback errors, flush gating before LOADCOMPLETED, queue depth, singleton
enforcement and its `InUse()` query, failure handling, teardown). During
development the teardown order was additionally run under ThreadSanitizer
against the threaded fake callback.

## Standalone probe (`tools/ndl-demo`)

`ndl_demo` feeds an Annex-B elementary stream into NDL and prints callback
events, queue depth, timing and errors. It checks the assumptions listed in
"Open points" on a real TV. Without `--pace` it feeds as fast as NDL accepts the
access units, so the printed rate is throughput; with `--pace` it sleeps to the
stream frame rate and the printed rate shows whether NDL keeps that rate.

```sh
make -C tools/ndl-demo                        # host build
make -C tools/ndl-demo CXX=<arm cross g++>    # device build (dynamic, see below)
```

An elementary stream can be extracted with:

```sh
ffmpeg -i input.mp4 -c copy -bsf:v h264_mp4toannexb -f h264 stream.h264
ffmpeg -i input.mp4 -c copy -bsf:v hevc_mp4toannexb -f hevc stream.h265
```

Example session on the TV (app id from the launcher environment, H.264 1080p30):

```sh
APPID=<your.app.id> ./ndl_demo --codec h264 --size 1920x1080 --fps 30 stream.h264
APPID=<your.app.id> ./ndl_demo --pts-unit us stream.h264     # compare PTS units
APPID=<your.app.id> ./ndl_demo --pace --loop --max-frames 3000 stream.h264
```

The probe needs a dynamically linked ARM binary that can `dlopen` the TV's
`/usr/lib/libNDL_directmedia.so.1`: a static build (musl or `-static` glibc)
cannot open shared libraries, so build it against a glibc-based ARM cross
toolchain (or the webOS SDK) that matches the TV's userspace ABI.

## Gecko integration

```sh
scripts/apply-to-gecko.sh /path/to/firefox-esr153
cd /path/to/firefox-esr153 && ./mach build
```

The script copies `gecko/*.{h,cpp}` and `src/*` into
`dom/media/platforms/webos/` and applies the three patches: register the module
in `PDMFactory::CreateRddPDMs()`, `CreateContentPDMs()` and
`CreateDefaultPDMs()` before the FFmpeg/ffvpx entries (`MOZ_WIDGET_GTK`),
declare the prefs in `modules/libpref/init/StaticPrefList.yaml`, and add the
subdirectory to `dom/media/platforms/moz.build`.

The module has no link dependency on NDL (everything goes through `dlopen`), so
the build works on any machine.

For the punch-through, apply
`gecko/patches-adapter-webos-xdg-hole.patch` to the webOS Firefox port's
`src/webos-xdg.c`: after each flat-mode copy into the overlay buffer it clears
the rectangle named by `WEBOS_NDL_HOLE` to transparent black and logs rectangle
changes. Whether the webOS compositor really shows the video plane through a
transparent area of the window surface has to be confirmed on a device.

## Device notes (measured over SSH on a 2021 LG OLED, webOS 6.3.2)

* `libNDL_directmedia.so.1` exists with the expected API v2 exports; the
  `NDL_DIRECTMEDIA_DATA_INFO` struct is 48 bytes on the device, matching the
  8-byte-aligned layout in `src/ndl_abi.h`.
* `NDL_DirectMediaInit(app_id, cb)` returns 0 even from a plain SSH shell
  (it internally tries to create an SDL exported window and reports
  "no video device", which is harmless).
* `NDL_DirectMediaSetAppState(FOREGROUND)` returns -1 in that context and
  `NDL_DirectMediaLoad` blocks indefinitely (still blocked after 75 s): NDL needs
  the process to be a launched foreground webOS app with a window. The pipeline
  code therefore always runs inside the browser's RDD/content process of the
  running app.
* `MRCGetMaxVideoResolution` in `libmedia-resource-calculator.so.1` returns 1
  (not 0) while filling the limits: codec 1 (Etc) 1920x1088@60, codec 2 (H.264,
  `1 << 1`) 4096x2304@60, codec 4 (HEVC, `1 << 2`) 7680x4320@60. The capability
  query accepts the limits whenever they are filled and plausible.
* The device helpers used for these checks (probe, library copies) are kept
  outside this repository.

## Open points

These are unverifiable without a running TV and the probe is meant to settle
them:

1. Unit of the `pts` argument of `NDL_DirectVideoPlay`: public clients disagree
   between milliseconds and microseconds. Default is milliseconds, switch with
   `media.webos.ndl.pts-microseconds`.
   Likewise `NDL_DirectMediaInit` is declared with one argument in the v2 header
   and with two (resource released callback) in the shared header; the code
   calls it with two arguments (`app_id` and a trampoline), which is safe for
   both and turns a "resource released by the TV" notification into a decoder
   error instead of a frozen picture.
2. `NDL_DirectVideoGetRenderBufferLength` is documented by reverse-engineered
   headers as a frame count; observed values stay at 0-1 on several devices.
   The code treats failures and negative values as "unknown" and never blocks on
   it.
3. A video-only NDL pipeline is reported to ignore PTS and present at feed
   cadence; `NDL_DirectVideoPlay` blocking when the queue is full is what paces
   the decoder, so A/V sync against the FFmpeg audio decoder has to be measured.
4. Whether `NDL_DirectVideoFlushRenderBuffer` may be called mid-stream without
   breaking pacing; the code only flushes after `LOADCOMPLETED`.
5. Whether a transparent rectangle in the window copy is enough for the
   compositor to show the plane (or whether the surface must be declared
   non-opaque). Needs the adapter patch and a device test.
6. The NDL plane area: Gecko's decoder API provides no on-screen video rectangle.
   Until the adapter writes `WEBOS_NDL_AREA`, the area is the whole application
   window, which is correct for video that fills the window and misplaces planes
   for small inline videos.
7. HEVC, VP9 and AV1: HEVC is enabled only when the TV's resource calculator
   reports limits, VP9/AV1 stay disabled (no runtime probe is known); 10-bit and
   HDR are rejected (`COLOR_8` only) until `NDL_DirectVideoSetHDRInfo` is tested.
8. Only 8-bit 4:2:0 mono streams; only one NDL video stream per process (NDL
   DirectMedia is global state), a second stream falls back to software.

## References

* NDL DirectMedia headers and stubs: <https://github.com/webosbrew/tv-native-apis>,
  maintained headers in <https://github.com/webosbrew/webos-userland>
* Working NDL clients: <https://github.com/webosbrew/samples>,
  <https://github.com/mariotaku/ss4s>,
  <https://github.com/punktfunk/client-webos>,
  <https://github.com/renjfk/hotaru-webos>
* webOS video path through StarfishMediaAPIs:
  <https://github.com/sostk/webos-wpe-browser>
* Firefox port for webOS (adapter library, flat mode):
  <https://github.com/gprot42/webos-firefox>
* Gecko interfaces: `dom/media/platforms/PlatformDecoderModule.h` (ESR 153)

## License

GNU Affero General Public License v3.0 or later, see [LICENSE](LICENSE).
The NDL ABI declarations in `src/ndl_abi.h` and the API notes in
`docs/ndl-api.md` are derived from the public-domain headers of
webosbrew/tv-native-apis.
