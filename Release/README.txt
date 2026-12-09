TIME DUST 1.0.0 — D.A PRODUCTION
===============================

TIME-DUST-1.0.0-Windows-x64-VST3.zip
    TIME DUST.vst3/  -> 64-bit Windows VST3 (VST 3.8.0, category Fx)

    Install:
      Copy the whole "TIME DUST.vst3" folder into
        C:\Program Files\Common Files\VST3\
      (or C:\Users\<you>\AppData\Roaming\VST3\ for a user install)
      Restart / rescan plug-ins in your DAW.

TIME-DUST-1.0.0-macOS-Universal-AU.zip
    TIME DUST.component  -> Audio Unit (aufx / TmDs / DaPr), arm64 + x86_64
    TIME DUST.vst3       -> VST3, arm64 + x86_64

    Install:
      cp -R "TIME DUST.component" ~/Library/Audio/Plug-Ins/Components/
      cp -R "TIME DUST.vst3"      ~/Library/Audio/Plug-Ins/VST3/
      (use /Library/... instead of ~/Library/... for all users)

      Then either restart the host, or run:
        sudo killall -9 AudioComponentRegistrar
      Logic / GarageBand users can force a rescan with:
        /System/Applications/Utilities/Audio\ MIDI\ Setup.app
        -> Window -> Audio Units Manager -> Reset & Rescan

    If macOS quarantined the downloaded zip, clear it once:
        xattr -dr com.apple.quarantine "TIME DUST.component"
        xattr -dr com.apple.quarantine "TIME DUST.vst3"

The binaries are unsigned/ad-hoc signed developer builds. They load locally
(auval passes), but for distribution they must be signed with a Developer ID
certificate and notarised by Apple.

Controls: AGE, DUST, DRIFT, LOSS, WARMTH, TONE, MIX, OUTPUT, MODE
(STATIC / EVOLVE), EVOLVE TIME, patch browser with 50 factory presets,
A/B compare, undo/redo. The plug-in reports 18 ms latency.
