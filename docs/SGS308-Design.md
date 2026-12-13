# SGS 308 Design — Triple Envelope Tracker and Preamplifier

Build-ready design based on the Model 230e specification in the workspace guidelines (`Buchla Modulation Design Spec.md`, Model 230e section) plus owner decisions locked during co-design on 2026-12-11. Items labelled **clone decision** are deliberate choices where sources are silent or versions differ; implement as written.

## 1. Identity and packaging

- Module spoken name: **SGS 308**. Description field subtitle: "Triple Envelope Tracker and Preamplifier — three preamplifiers with envelope followers and pulse outputs, in the Buchla 230e manner."
- Plugin slug: `SGS308`. Brand: Warrior Audio Labs. Test build file: `SGS308-mac-arm64.vcvplugin`.
- Package lives in `SGS Buchla-style Modules/SGS308/`. Monophonic per channel (channel 1 only if a polyphonic cable arrives).

## 2. Panel

- Size: **28HP wide (420 px) × standard Rack height (380 px)**.
- Layout: three vertical channel strips (centres x = 70, 210, 350), shared outputs and status field along the bottom.
- Per-strip centres (add strip centre x):
  - Audio Input jack (0, 52); Gain knob (0, 96).
  - Preamp Output jack (−30, 138); Follower Audio Input jack (+30, 138).
  - Sensitivity knob (0, 182).
  - Decay Time knob (−30, 226); Pulse Response switch, CKSS (+30, 226).
  - Envelope CV Output 1 jack (−30, 270); Envelope CV Output 2 jack (+30, 270).
  - Pulse Output jack (0, 310).
- Shared bottom: Mixed Preamplifier Output jack (70, 340), Expand Input jack (210, 340), status text field centred at (300, 356) spanning x ≈ 270–390 (see §9 for exact widget sizing in code; it must not overlap the bottom-right screw at (405, 365)).
- Screws: standard four corners. SVG (`res/SGS308.svg`, 420×380): title "SGS 308", subtitle "Triple Envelope Tracker and Preamplifier", channel numbers 1/2/3 at strip tops, small labels (Audio In, Gain, Preamp Out, Follower In, Sensitivity, Decay, Response, Env Out 1/2, Pulse, Mixed/Expand). All text inside panel; artwork secondary.
- Widget creation order is the §4 tab order, independent of coordinates.

## 3. Architecture summary

Each channel: Audio Input → Gain (dB) → Preamp Output, internally normalled to the envelope follower input (patching Follower Audio Input replaces the normal). Follower: rectify, sensitivity gain, fast-attack/decay smoothing to an Envelope CV (duplicated outputs, clone addition), plus a Pulse Output in Sustained gate mode or Transient onset mode. The three preamps sum to the Mixed Preamplifier Output; Expand Input adds into that mix.

## 4. Tab order (creation order, exact)

Per channel 1, 2, 3: Audio Input port, Gain knob, Preamp Output port, Follower Audio Input port, Sensitivity knob, Decay Time knob, Pulse Response switch, Envelope CV Output 1 port, Envelope CV Output 2 port, Pulse Output port.
Then: Mixed Preamplifier Output port, Expand Input port, status text field (after all ports).

Totals: **12 parameters, 7 inputs, 13 outputs** plus 1 status field (33 tab stops).

## 5. Parameters (IDs are build contract)

Per channel: Gain = base+0, Sensitivity = base+1, Decay = base+2, PulseResponse = base+3, base = channel×4. `PARAMS_LEN = 12`.

| Parameter | Widget | Range | Default | Randomize |
|---|---|---|---|---|
| Gain | RoundBlackKnob | −20…+60 dB, linear in dB | 0 dB | On |
| Sensitivity | RoundBlackKnob | −40…+40 dB, linear in dB | 0 dB | On |
| Decay time | RoundBlackKnob log normalised→1 ms–5 s (`t = 0.001 × 5000^v`) | §7 display | 0.5 s (v≈0.729) | On |
| Pulse response | CKSS switch | 0 Sustained, 1 Transient | 0 Sustained | **Off** |

Names (exact pattern): "Channel 1 gain", "Channel 1 sensitivity", "Channel 1 decay time", "Channel 1 pulse response", and equivalents for channels 2 and 3. Gain/Sensitivity display decibels; Decay display speaks ms/s (§7).

## 6. Ports (IDs are build contract)

Inputs in tab order: Ch1 Audio 0, Ch1 Follower Audio 1, Ch2 Audio 2, Ch2 Follower 3, Ch3 Audio 4, Ch3 Follower 5, Expand 6. `INPUTS_LEN = 7`.
Outputs in tab order: Ch1 Preamp 0, Ch1 Envelope CV 1 = 1, Ch1 Envelope CV 2 = 2, Ch1 Pulse 3, Ch2 Preamp 4, Ch2 Env 1 = 5, Ch2 Env 2 = 6, Ch2 Pulse 7, Ch3 Preamp 8, Ch3 Env 1 = 9, Ch3 Env 2 = 10, Ch3 Pulse 11, Mixed Preamp 12. `OUTPUTS_LEN = 13`.

Names (exact pattern): "Channel 1 audio input", "Channel 1 preamp output", "Channel 1 follower audio input, normalled to Channel 1 preamp output", "Channel 1 envelope CV output 1", "Channel 1 envelope CV output 2", "Channel 1 pulse output", and equivalents for channels 2 and 3; plus "Mixed preamplifier output", "Expand input".

## 7. Signal chain (locked model)

All inputs sanitised (`isfinite`, non-finite → 0) and clamped to ±10 V before use unless stated pre-clamp below. Parameters sanitised/clamped per §5.

1. **Preamp:** `preamp = clamp(audioIn × 10^(gainDb/20), −10, 10)`. Mixed sum accumulates the clamped preamp signals.
2. **Follower source:** Follower Audio Input value if connected, else that channel's clamped preamp signal (the normalled connection, §6 names state it).
3. **Envelope:** `target = abs(followerIn) × 10^(sensitivityDb/20)` (not clamped; used for overload). Fast attack: if `target > envState`, `envState = target`. Else exponential decay toward target: `envState += (1 − exp(−dt/decay)) × (target − envState)` with decay = Decay Time seconds (log knob §5, display speaks the knob seconds; there is no Decay CV on this module). Envelope CV outputs = `clamp(envState, 0, 10)`, duplicated identically.
4. **Overload state (per channel):** `envState > 10` (pre-clamp), exposed via the status field (§9).
5. **Mixed output:** `clamp(sum of three preamp signals + expandInput(sanitised, 0 if unpatched), −10, 10)`.

## 8. Pulse response (locked definitions)

- **Sustained:** Pulse Output = 10 V while `envState ≥ 5`, else 0 V (the documented ≈5 V threshold; Eurorack-version differences are recorded in the source spec and this clone uses 5.0 V exactly).
- **Transient:** a trailing floor tracker follows `envState` instantly downward and rises toward it with the Decay Time constant. An onset fires a 1 ms, 10 V pulse when `envState − floor ≥ 2 V` while the envelope is rising and the lockout timer (set to Decay Time after each fired pulse, counting down per sample) has expired. Absolute level is otherwise irrelevant.
- Pulse Response is a per-channel switch; switching updates behaviour from the next sample with no state jumps (envelope state is shared).

## 9. Status field (locked)

One tabbable read-only `ui::TextField` widget, created last in tab order (§4), updated from the widget's `step()` from per-channel overload booleans maintained by the module. Text format exactly: "Channel 1 overload, Channel 2 normal, Channel 3 normal" with per-channel words substituted. It is a display widget, not a parameter: it has no ID, does not randomize, and is not stored. LED artwork on the panel, if any, is decorative only and never the sole indication.

## 10. Defaults, reset, randomize (locked)

- New module: Gain 0 dB, Sensitivity 0 dB, Decay 0.5 s, Pulse Response Sustained on all channels.
- `onReset`: Rack restores parameter defaults; module clears envelope states, floor trackers, lockout timers, pulse generators, and overload flags (status reads all-normal). No stored JSON state exists (all behaviour is parameters), so no `dataToJson` override is needed.
- Randomize: Gain, Sensitivity, and Decay randomize; Pulse Response switches have `randomizeEnabled=false`.

## 11. Factory presets (three, locked set)

Files in `presets/SGS308/*.vcvpreset`, identical settings on all three channels:

| Preset | Gain | Sensitivity | Decay | Response |
|---|---|---|---|---|
| Sustained Gate | 0 dB | 0 dB | 0.5 s | Sustained |
| Transient Drums | 0 dB | +6 dB | 0.1 s | Transient |
| Sensitive Swell | 0 dB | +12 dB | 3 s | Sustained |

## 12. Package file structure and verification (build contract)

```
SGS308/
  Makefile
  plugin.json               (slug SGS308, name "SGS 308", brand Warrior Audio Labs, version 2.0.0, GPL-3.0-or-later)
  src/plugin.cpp
  src/SGS308.cpp            (module + widget per §§2–10)
  src/EnvelopeTracker.hpp   (Rack-free envelope + transient detector)
  res/SGS308.svg            (420×380 panel per §2)
  presets/SGS308/*.vcvpreset (three files per §11)
```

Per `docs/Build-Checklist.md`, plus SGS 308-specific tests (standalone harness against `EnvelopeTracker.hpp`):

1. Envelope: DC/step input at Sensitivity 0 dB reaches the rectified level immediately (fast attack) and decays to 36.8% after one Decay Time at 0.5 s; Sensitivity +6 dB doubles the tracked level; output clamps at 10 V with overload true while pre-clamp state >10.
2. Normal: follower unpatched uses the gain-adjusted preamp signal (Gain +20 dB multiplies tracked level ×10 vs 0 dB); patching Follower Audio Input overrides it completely.
3. Sustained: gate high exactly while env ≥5 V across a scripted rise/fall.
4. Transient: a 3 V onset from silence fires one 1 ms pulse; a second onset inside the lockout is ignored; the same onset after lockout expiry fires again; slow swells below the 2 V floor-relative rise do not fire.
5. Mix/Expand: three 2 V preamps + 1 V expand read 7 V at Mixed output (clamped at ±10 V with hotter inputs).
6. Status text logic produces the exact §9 string for representative overload patterns (unit-test the formatting helper if extracted).
7. Static: 12 params / 7 inputs / 13 outputs (+ status field last) in §4 order; no duplicate names; widgets inside 420×380.
8. Compile clean + `-Wall -Wextra` syntax clean. Owner VoiceOver/ear test at build-cycle end.

## 13. Clone decisions and deviations summary

- Decay range 1 ms–5 s follows the Eurorack 230t documentation and Rack-user expectations in preference to the 230e 0.1–10 s range (locked owner decision for Rack compatibility; version difference recorded in the source spec).
- Knob-based continuous Gain/Sensitivity replace hardware button gain sets; phantom power and physical XLR/−inch combination inputs are hardware aspects omitted by design (Rack ports only).
- Fast-attack envelope, 5 V sustained threshold, transient floor/lockout detector, and duplicate envelope outputs are clone formalisations/additions (§§7–8) realising documented behaviour.
- Overload is a spoken status field state, not LED colour (§9).

## 14. Acceptance criteria

Complete when implemented exactly as above, Build Checklist Gates 1–8 pass (including §12 tests), the three presets load, packaging/installation is hash-verified on go-ahead, and the plain-English completion report is delivered with owner runtime testing pending at build-cycle end.
