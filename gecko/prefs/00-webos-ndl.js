// Prefs of the WebOS NDL hardware video decoder (dom/media/platforms/webos).
// The authoritative defaults live in modules/libpref/init/StaticPrefList.yaml
// (patch 0002); copy this file into <runtime>/defaults/pref/ to change them in
// an installed build without rebuilding.

// Master switch. false = the module stays inactive, FFmpeg decodes in software.
pref("media.webos.ndl.enabled", true);

// Debug switch: keep the software decoder even when NDL is available.
pref("media.webos.ndl.force-software", false);

// Verbose log lines (stderr, "webos-ndl:" prefix).
pref("media.webos.ndl.debug", false);

// Unit of the timestamp passed to NDL_DirectVideoPlay. Public clients disagree
// between milliseconds (false) and microseconds (true); verify on the device.
pref("media.webos.ndl.pts-microseconds", false);

// Render queue length (frames) at which NDL starts dropping; 0 = do not call.
pref("media.webos.ndl.drop-threshold", 0);

// How long one access unit may be refused before the decoder fails (ms).
pref("media.webos.ndl.feed-wait-ms", 2000);

// How long the first access unit waits for NDL's LOADCOMPLETED event (ms).
pref("media.webos.ndl.load-wait-ms", 5000);

// Largest resolution handed to NDL when the TV reports no limits.
pref("media.webos.ndl.max-width", 3840);
pref("media.webos.ndl.max-height", 2160);

// Hardware failures after which the module stops trying (0 = never stop).
pref("media.webos.ndl.failed-count-threshold", 3);
