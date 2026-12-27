"""ZYGOTE GATE factory preset authoring.

Every preset is written by hand here (base = the suggested settings of an operating mode, then the
values that make the preset what it is) and exported as a versioned, human-readable JSON file:

    Presets/Factory/<category-slug>/<category>--<name>.json

Run:  .venv\\Scripts\\python.exe Presets\\Authoring\\factory_presets.py
The plugin embeds the JSON files at build time; the test suite loads and renders every one.
"""
from __future__ import annotations

import copy
import json
import re
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Presets" / "Factory"

# Mirror of dsp::modeDefaults (Source/DSP/ZSCA/ZscaStrategy.cpp). Keys are parameter IDs.
COMMON = {
    "inputGain": 0.0, "outputGain": 0.0, "stereoLink": 1.0, "scHpf": 80.0, "scLpf": 20000.0,
    "lookahead": 1.5, "coordination": "Coordinated", "floorMode": "Auto", "floorValue": -70.0,
    # v0.2: written explicitly so that every preset states every sound parameter
    "outputSafe": True, "stereoMode": "L/R", "scBellFreq": 2500.0, "scBellGain": 0.0, "scBellQ": 1.0,
    "gateFunction": "Gate", "gateThreshMode": "Absolute", "gateOffset": 18.0, "expMode": "Downward",
    "limTpGuard": True, "limReleaseStyle": "Mode",
    # v0.3
    "gateVoice": 0.0,
}


def gate(on, thr, rng, att, hold, rel, hyst, floor=-120.0, det="Hybrid", pres=0.5, breath=0.0):
    return {"gateOn": on, "gateThreshold": thr, "gateRange": rng, "gateAttack": att, "gateHold": hold,
            "gateRelease": rel, "gateHysteresis": hyst, "gateFloor": floor, "gateDetector": det,
            "gatePreserve": pres, "gateBreath": breath}


def exp(on, thr, ratio, knee, att, rel, rng, det="RMS", char="Custom", offset=10.0, adapt=0.5):
    return {"expOn": on, "expThreshold": thr, "expRatio": ratio, "expKnee": knee, "expAttack": att,
            "expRelease": rel, "expRange": rng, "expDetector": det, "expCharacter": char,
            "expFloorOffset": offset, "expAdaptiveRelease": adapt}


def lim(on, inp, thr, ceil, rel, la, tp=True, os="1x", soft=0.0, trans=0.5, link=1.0):
    return {"limOn": on, "limInput": inp, "limThreshold": thr, "limCeiling": ceil, "limRelease": rel,
            "limLookahead": la, "limTruePeak": tp, "limOversampling": os, "limSoftClip": soft,
            "limTransient": trans, "limLink": link}


MODES = {
    "Vocal Cleanup": {**COMMON, **gate(True, -52, 30, 1.0, 50, 180, 6, pres=0.6, breath=0.3),
                      **exp(True, -45, 2.0, 6, 3, 150, 15, char="Moderate", adapt=0.5),
                      **lim(True, 0, -1, -1, 60, 1.5, trans=0.5)},
    "Podcast": {**COMMON, "scHpf": 100.0, **gate(True, -50, 24, 1.5, 80, 250, 8, pres=0.7, breath=0.5),
                **exp(True, -45, 2.0, 6, 3, 200, 12, char="Adaptive", adapt=0.6),
                **lim(True, 0, -1, -1, 80, 1.5, trans=0.5)},
    "Broadcast": {**COMMON, "scHpf": 100.0, **gate(True, -45, 40, 0.8, 60, 150, 6, pres=0.5, breath=0.2),
                  **exp(True, -40, 2.5, 8, 2, 120, 20, char="Moderate", adapt=0.4),
                  **lim(True, 2, -3, -1, 50, 1.5, trans=0.5)},
    "Singing": {**COMMON, **gate(True, -55, 20, 2.0, 120, 400, 8, pres=0.85, breath=0.6),
                **exp(True, -50, 1.5, 12, 5, 300, 10, char="Gentle", adapt=0.7),
                **lim(True, 0, -1, -1, 100, 2.0, trans=0.6)},
    "Streaming": {**COMMON, "scHpf": 100.0, **gate(True, -48, 30, 1.0, 100, 250, 8, pres=0.6, breath=0.3),
                  **exp(True, -45, 2.0, 6, 3, 180, 18, char="Adaptive", offset=12, adapt=0.5),
                  **lim(True, 3, -4, -1, 80, 1.5, trans=0.5)},
    "Instrumental": {**COMMON, "scHpf": 20.0, "lookahead": 1.0, **gate(True, -50, 40, 0.5, 40, 120, 6, pres=0.4),
                     **exp(False, -45, 2.0, 6, 2, 100, 20, adapt=0.3),
                     **lim(True, 0, -1, -1, 40, 1.5, trans=0.6)},
    "Transient Control": {**COMMON, "scHpf": 20.0, "lookahead": 1.0,
                          **gate(True, -40, 50, 0.2, 20, 80, 6, det="Peak", pres=0.3),
                          **exp(False, -40, 3.0, 4, 1, 80, 25, det="Peak", adapt=0.2),
                          **lim(True, 0, -1, -1, 30, 1.0, os="4x", soft=0.3, trans=0.9)},
    "Transparent": {**COMMON, "scHpf": 60.0, **gate(True, -60, 12, 2.0, 100, 300, 8, pres=0.8, breath=0.6),
                    **exp(True, -55, 1.5, 12, 5, 250, 8, char="Gentle", adapt=0.6),
                    **lim(True, 0, -0.5, -0.5, 100, 2.0, trans=0.4)},
}

PRESETS: list[dict] = []


def preset(category, name, mode, description, source, expected, limitations, **params):
    p = copy.deepcopy(MODES[mode])
    p["mode"] = mode
    p.update(params)
    if p.get("limSoftClip", 0.0) > 0.0 and p.get("limOversampling") == "1x":
        p["limOversampling"] = "4x"  # the soft clipper is oversampled; 1x would alias
    PRESETS.append({"category": category, "name": name, "description": description, "intendedSource": source,
                    "expectedBehavior": expected, "limitations": limitations, "parameters": p})


VC, PC, VO, SG, GT, EX, LM, CB, IN, SL, ST = ("Vocal Cleanup", "Podcast", "Voice-Over", "Singing", "Gate",
                                               "Expansion", "Limiting", "Combined Processing", "Instruments",
                                               "Streaming and Live", "Stereo and Special")

# ------------------------------------------------------------------------------------------------
# VOCAL CLEANUP
preset(VC, "Studio Vocal Cleanup", "Vocal Cleanup",
       "Balanced cleanup for a vocal recorded in a treated room: gate for the pauses, moderate expansion for the low-level noise between words, transparent peak safety.",
       "Condenser or dynamic vocal, treated room, noise floor around -60 to -70 dBFS.",
       "Pauses drop by about 30 dB, word endings and soft consonants stay intact, peaks never exceed -1 dBTP.",
       "Needs at least ~20 dB between the quietest words and the noise floor; set the threshold just above the floor if words are very soft.")
preset(VC, "Gentle Room Noise", "Transparent",
       "Light touch for a slightly noisy room: shallow gate and gentle expansion, nothing that pumps.",
       "Voice in a quiet but untreated room (floor -55 to -65 dBFS).",
       "Room noise in pauses about 10-12 dB lower; breaths audible but softer.",
       "Not meant for strong noise; for loud fans use Computer Fan Noise.",
       gateRange=12.0, gateThreshold=-58.0, expRange=8.0)
preset(VC, "Close Condenser Cleanup", "Vocal Cleanup",
       "Close-miked condenser: high sensitivity picks up room and computer noise; deeper gate with strong tail preservation keeps the intimacy.",
       "Large-diaphragm condenser at 10-20 cm.",
       "Quiet passages stay natural, room noise drops about 35 dB in pauses.",
       "Plosive-heavy recordings may open the gate on pops (raise SC HPF if so).",
       gateRange=35.0, gatePreserve=0.75, gateBreath=0.4, scHpf=90.0)
preset(VC, "Dynamic Microphone Cleanup", "Vocal Cleanup",
       "Dynamic mics have lower output: threshold lower, faster attack, moderate range.",
       "Dynamic vocal microphone (SM7B-type use case) with preamp gain noise.",
       "Preamp hiss in pauses about 30 dB lower; transients of the voice unaffected.",
       "Very low-level recordings: raise Input first so the voice sits well above the threshold.",
       gateThreshold=-56.0, gateAttack=0.8, expThreshold=-50.0)
preset(VC, "Ribbon Microphone Cleanup", "Vocal Cleanup",
       "Ribbons are dark and quiet: low threshold, gentle expansion, long release so the warm tails fade naturally.",
       "Ribbon microphone with high preamp gain (hiss-dominated floor).",
       "Hiss reduced in pauses without dulling the voice; tails decay smoothly.",
       "Gain-staging hiss above -50 dBFS cannot be removed without touching quiet words.",
       gateThreshold=-58.0, gateRelease=300.0, gatePreserve=0.8, expCharacter="Gentle", expRelease=250.0, scHpf=60.0)
preset(VC, "Quiet Room Recording", "Transparent",
       "Already quiet recording: only the deepest pauses are lowered, almost nothing else happens.",
       "Professional booth, floor below -70 dBFS.",
       "Inaudible operation; pauses 12 dB quieter, peaks protected at -0.5 dBTP.",
       "Little benefit on noisy material.",
       gateThreshold=-64.0)
preset(VC, "Home Studio Cleanup", "Vocal Cleanup",
       "Typical home studio: untreated room, computer nearby. Adaptive floor expansion follows the noise as it changes.",
       "Vocal recorded in a bedroom or office.",
       "Pauses about 28 dB lower, reflections at word ends shortened but not chopped.",
       "Strong room reverberation cannot be removed by gating; it can only be shortened.",
       expCharacter="Adaptive", expFloorOffset=9.0, gateRange=28.0, gatePreserve=0.65)
preset(VC, "Background Noise Control", "Broadcast",
       "Stronger control for steady background noise: deeper gate, aggressive expansion just above the floor.",
       "Voice with continuous noise (traffic hum, HVAC) 25-35 dB below speech.",
       "Noise between words strongly reduced; voice preserved.",
       "Noise louder than the softest syllables will make those syllables expand too.",
       gateRange=40.0, expCharacter="Adaptive", expFloorOffset=8.0, expRange=24.0)
preset(VC, "Intimate Recording", "Singing",
       "Soft, close voice: long hold, high preservation and breath relief keep every detail of an intimate take.",
       "Whispered or very soft vocal close to the microphone.",
       "Noise reduced in real pauses only; breaths kept at reduced level.",
       "Very low signal-to-noise recordings may keep the gate open on noise peaks.",
       gateThreshold=-60.0, gateRange=18.0, gateBreath=0.7)
preset(VC, "Laptop Microphone Rescue", "Streaming",
       "Built-in microphones capture fan and keyboard noise: deep expansion just above the tracked floor, fast reopening for consonants.",
       "Laptop or webcam microphone, voice at 40-60 cm.",
       "Fan noise largely removed between words; speech intelligibility preserved.",
       "Keyboard clicks louder than speech cannot be gated without gating speech.",
       expFloorOffset=10.0, expRange=22.0, gateRange=32.0, scHpf=150.0)
preset(VC, "Lavalier Cleanup", "Podcast",
       "Lavalier microphones pick up clothing rustle and room: medium gate with breath relief.",
       "Lavalier on the chest, interview or presentation.",
       "Rustle in pauses reduced, voice natural.",
       "Rustle during speech remains.",
       gateThreshold=-48.0, gateRange=28.0, scHpf=120.0)
preset(VC, "USB Microphone Cleanup", "Streaming",
       "USB condensers often have a higher noise floor: adaptive expansion plus gate.",
       "USB condenser microphone at desk distance.",
       "Floor noise 25-30 dB lower in pauses.",
       "Built-in DSP of some USB microphones may already gate; check for double gating.",
       inputGain=0.0, limInput=0.0)
preset(VC, "Headset Microphone", "Streaming",
       "Headset microphones are close and directional: faster gate, short hold, breath relief off (breath noise is close and loud).",
       "Gaming or broadcast headset microphone.",
       "Breath and mouth noise between sentences reduced.",
       "Close breathing above the threshold opens the gate.",
       gateHold=60.0, gateBreath=0.0, gateThreshold=-45.0)
preset(VC, "Air Conditioner Room", "Broadcast",
       "Steady broadband HVAC noise: floor tracking with adaptive expansion and a low-cut on the detector.",
       "Office or studio with air conditioning.",
       "HVAC hiss reduced by about 20 dB between words.",
       "HVAC noise under the voice itself remains; use spectral noise reduction for that.",
       expCharacter="Adaptive", expFloorOffset=9.0, scHpf=150.0)
preset(VC, "Computer Fan Noise", "Streaming",
       "Fan noise with a tonal component: detector filtered above the fan hum, floor-relative expansion.",
       "Recording next to a computer or console.",
       "Fan noise reduced in pauses; voice intact.",
       "Fans whose noise is within ~15 dB of the voice limit what any gate can do.",
       scHpf=200.0, expFloorOffset=10.0)
preset(VC, "Street Noise Through Window", "Broadcast",
       "Intermittent traffic: hold and hysteresis chosen so that passing noise does not chatter the gate.",
       "Room facing a street, voice recorded at moderate distance.",
       "Steady street noise reduced; louder passing events may briefly open the gate.",
       "Non-stationary noise (horns, voices) is not distinguishable from speech by level.",
       gateHysteresis=8.0, gateHold=90.0, floorMode="Auto")
preset(VC, "Untreated Room Tails", "Vocal Cleanup",
       "Shortens audible room decay after words while keeping the natural word endings.",
       "Voice in a reverberant untreated room.",
       "Room tail after each phrase shortened; words keep their endings.",
       "Reverberation inside the words is not reduced.",
       gatePreserve=0.45, gateRelease=140.0, expCharacter="Moderate", expRange=18.0)
preset(VC, "Booth Vocal Polish", "Transparent",
       "Final polish for booth recordings: inaudible pause cleanup and true-peak safety.",
       "Vocal booth recording.",
       "Silence between takes is silent, nothing else changes.",
       "Not intended for noisy material.",
       gateRange=18.0, gateThreshold=-62.0)

# ------------------------------------------------------------------------------------------------
# PODCAST
preset(PC, "Natural Podcast", "Podcast",
       "Natural dialogue control: breaths kept at a reduced level, word endings preserved, gentle floor expansion.",
       "Podcast voice, dynamic or condenser microphone.",
       "Room noise 24 dB lower in pauses, conversational feel intact.",
       "Two hosts on one microphone need a lower threshold.")
preset(PC, "Intimate Dialogue", "Podcast",
       "Close, soft dialogue with long tails: high preservation, long hold, shallow range.",
       "Soft-spoken host close to the microphone.",
       "Pauses quieter, nothing chopped.",
       "Not for noisy rooms.",
       gateRange=18.0, gateHold=120.0, gatePreserve=0.85)
preset(PC, "Professional Speech", "Broadcast",
       "Consistent, clean speech for presentations and corporate content.",
       "Presenter or corporate voice.",
       "Clean pauses, steady peaks at -1 dBTP.",
       "Expressive whispering may be expanded.",
       gateRange=32.0)
preset(PC, "Deep Narration", "Podcast",
       "Low, resonant voice: detector high-pass lower so the body of the voice drives the gate, long release.",
       "Deep male or low female narration.",
       "Smooth decays, noise reduced between sentences.",
       "Low-frequency rumble opens the gate if SC HPF is set too low.",
       scHpf=70.0, gateRelease=320.0, gatePreserve=0.8)
preset(PC, "Audiobook", "Podcast",
       "Long-form reading: consistent pauses, breaths softened but present, true-peak safe at -1 dBTP.",
       "Audiobook narration.",
       "Even pauses, natural breathing, peaks protected.",
       "Distribution platforms may require a specific noise floor; check with the engineering view.",
       gateRange=26.0, gateBreath=0.45, limCeiling=-1.0)
preset(PC, "Radio Dialogue", "Broadcast",
       "Radio-style dialogue: faster gate, firmer peak control with a soft-limiting threshold.",
       "Radio talk recording.",
       "Tight pauses, controlled peaks.",
       "Can sound tight on soft-spoken guests.",
       limThreshold=-4.0, limInput=2.0)
preset(PC, "Streaming Voice", "Streaming",
       "Live voice for streams: adaptive floor tracking for changing rooms, steady peak control.",
       "Streamer microphone in a gaming room.",
       "Background noise handled as it changes; consistent peaks.",
       "Game audio leaking into the microphone is treated as signal.")
preset(PC, "Interview", "Podcast",
       "Interview with a host and a guest on separate tracks: unlinked-friendly settings, moderate range.",
       "Interview track per speaker.",
       "Each speaker's pauses cleaned, crosstalk reduced.",
       "Loud crosstalk will open the gate.",
       gateRange=22.0, gateHysteresis=7.0)
preset(PC, "Remote Conversation", "Streaming",
       "Remote guest recorded at home: noisier floor, adaptive expansion, gentle gate.",
       "Remote guest track (local recording).",
       "Guest room noise reduced without chopping.",
       "Codec artefacts in compressed recordings are not repaired.",
       gateRange=20.0, expFloorOffset=11.0)
preset(PC, "Two-Host Studio", "Podcast",
       "Two microphones in one room: hysteresis and hold avoid chatter from the other host's bleed.",
       "Per-host microphone in a shared room.",
       "Bleed in pauses reduced, natural interplay.",
       "Overlapping speech keeps both gates open by design.",
       gateThreshold=-44.0, gateHysteresis=9.0, gateHold=110.0)
preset(PC, "Field Interview", "Streaming",
       "Outdoor or on-location interview: higher floor, adaptive floor, firm peaks.",
       "Handheld or shotgun microphone on location.",
       "Ambient noise reduced between answers.",
       "Wind noise is not removed (use a windscreen or high-pass filter).",
       scHpf=150.0, expFloorOffset=10.0, gateRange=24.0)
preset(PC, "Panel Discussion", "Podcast",
       "Several speakers: shallow gate, long hold, breaths kept.",
       "Per-speaker channel of a panel recording.",
       "Each mic quieter when its speaker is silent.",
       "Very close panel seating causes bleed above the threshold.",
       gateRange=16.0, gateHold=150.0)
preset(PC, "Solo Commentary", "Podcast",
       "Solo commentary track with consistent level: firmer gate.",
       "Single commentator.",
       "Clean pauses, natural speech.",
       "Very dynamic delivery may need a lower threshold.",
       gateRange=30.0)
preset(PC, "Whisper ASMR Voice", "Transparent",
       "Whisper and ASMR: very low threshold, breath relief at maximum, release long.",
       "Whispered voice at close distance.",
       "Hiss in true pauses reduced; whispers untouched.",
       "Whispers below the noise floor are indistinguishable from noise.",
       gateThreshold=-66.0, gateRange=10.0, gateBreath=0.9, gateRelease=400.0)
preset(PC, "Phone-Quality Guest", "Broadcast",
       "Band-limited guest audio: detector band-limited too, moderate gate.",
       "Telephone or low-bitrate VoIP guest.",
       "Line noise reduced between words.",
       "Codec noise during speech remains.",
       scHpf=250.0, scLpf=4000.0, gateRange=24.0)
preset(PC, "Video Call Guest", "Streaming",
       "Video-call guest track: floor tracking for changing noise, consonant-friendly reopening.",
       "Recorded video-call audio of a guest.",
       "Background noise reduced in pauses.",
       "Echo cancellation artefacts are not repaired.",
       gateRange=22.0, gatePreserve=0.7)

# ------------------------------------------------------------------------------------------------
# VOICE-OVER
preset(VO, "Commercial Voice-Over", "Broadcast",
       "Tight commercial read: deep gate, firm peak control with soft limiting.",
       "Commercial VO in a booth.",
       "Silent pauses, controlled peaks at -1 dBTP.",
       "Can feel tight on soft, intimate reads.",
       gateRange=45.0, limThreshold=-3.0)
preset(VO, "Documentary Narration", "Podcast",
       "Calm narration with long tails and natural breaths.",
       "Documentary narrator.",
       "Smooth pauses, breaths softened.",
       "Room noise above -50 dBFS needs spectral repair first.",
       gateRange=26.0, gatePreserve=0.8)
preset(VO, "E-Learning Voice", "Broadcast",
       "Clear, consistent instructional voice with clean pauses.",
       "Course or tutorial narration.",
       "Clean pauses between sentences, steady peaks.",
       "Expressive variation is reduced only at the floor.",
       gateRange=34.0)
preset(VO, "Character Voice", "Singing",
       "Expressive character performance: wide dynamics kept, gentle cleanup only.",
       "Animation or game character voice.",
       "Shouts and whispers preserved; noise reduced in pauses.",
       "Whispers close to the floor may be expanded slightly.",
       gateRange=24.0, limTransient=0.8)
preset(VO, "Trailer Voice", "Broadcast",
       "Big trailer read: firm peaks, deep pauses, soft clip helps dense delivery.",
       "Trailer or promo voice.",
       "Very clean pauses, dense controlled peaks.",
       "Soft clip adds slight saturation on the loudest peaks by design.",
       gateRange=50.0, limSoftClip=0.3, limInput=3.0)
preset(VO, "Explainer Video", "Podcast",
       "Friendly explainer read: natural pauses, consistent peaks.",
       "Explainer or product video voice.",
       "Clean, friendly delivery.",
       "None specific.",
       gateRange=28.0)
preset(VO, "Audiobook Chapter", "Podcast",
       "Long chapter recording: stable floor tracking, breaths kept, -1 dBTP.",
       "Audiobook chapter.",
       "Consistent pauses across the chapter.",
       "Edits with different room tone need consistent noise beds (use Gate Floor).",
       gateFloor=-75.0, gateRange=40.0)
preset(VO, "Meditation Voice", "Transparent",
       "Slow, soft guided-meditation voice: very long release and hold, breaths kept.",
       "Meditation or relaxation narration.",
       "Pauses quiet but never abrupt.",
       "Very low voices need a lower threshold.",
       gateRelease=500.0, gateHold=200.0, gateBreath=0.8)
preset(VO, "Announcer", "Broadcast",
       "Live-style announcer: fast gate, firm limiter.",
       "Event or stadium announcer recording.",
       "Tight, punchy, controlled.",
       "Crowd noise above the threshold keeps the gate open.",
       gateAttack=0.5, gateRelease=120.0)
preset(VO, "Dubbing Dialogue", "Podcast",
       "Dialogue replacement: consistent room-tone bed via the gate floor target.",
       "ADR / dubbing dialogue.",
       "Noise bed kept at a constant level instead of dropping to silence.",
       "Floor target relies on the floor estimate; check it in the engineering view.",
       gateFloor=-68.0, gateRange=40.0)

# ------------------------------------------------------------------------------------------------
# SINGING
preset(SG, "Natural Lead", "Singing",
       "Lead vocal with natural tails and breaths, gentle cleanup between phrases.",
       "Lead vocal in a studio.",
       "Phrases and their decays untouched; noise between phrases reduced.",
       "Headphone bleed above the threshold keeps the gate open.")
preset(SG, "Soft Ballad", "Singing",
       "Soft ballad: very high preservation, long release, shallow range.",
       "Soft, breathy ballad vocal.",
       "Every breath and decay preserved, noise reduced quietly.",
       "Minimal noise reduction by design.",
       gateRange=14.0, gateRelease=500.0, gatePreserve=0.95)
preset(SG, "Powerful Lead", "Singing",
       "Loud lead vocal: higher threshold, firmer limiter with transient awareness.",
       "Belting or rock lead vocal.",
       "Clean pauses, peaks controlled without flattening the performance.",
       "Very loud bleed from monitors may open the gate.",
       gateThreshold=-48.0, limTransient=0.7, limInput=2.0)
preset(SG, "Acoustic Vocal", "Singing",
       "Vocal recorded with acoustic instruments in the room: hysteresis against instrument bleed.",
       "Singer-songwriter vocal microphone.",
       "Instrument bleed reduced between vocal phrases.",
       "Instrument bleed during singing remains.",
       gateHysteresis=9.0, gateRange=16.0)
preset(SG, "Rock Vocal", "Broadcast",
       "Aggressive vocal: deeper gate, soft clip for density.",
       "Rock or metal vocal.",
       "Tight pauses, dense controlled peaks.",
       "Soft clip adds slight harmonic density.",
       gateRange=36.0, limSoftClip=0.25, limTransient=0.7)
preset(SG, "Backing Vocal", "Vocal Cleanup",
       "Backing vocals: tighter gate so that stacked parts stay clean.",
       "Backing vocal or double.",
       "Clean gaps between phrases for tidy stacks.",
       "Very breathy backing vocals may lose some breath.",
       gateRange=36.0, gatePreserve=0.5)
preset(SG, "Intimate Singing", "Singing",
       "Close, soft singing: breath relief high, low threshold.",
       "Close-miked soft singing.",
       "Intimate detail preserved.",
       "Little noise reduction on noisy recordings.",
       gateThreshold=-60.0, gateBreath=0.8, gateRange=16.0)
preset(SG, "Dynamic Singer", "Singing",
       "Singer with wide dynamics: adaptive floor expansion, transient-aware limiting.",
       "Expressive vocal with large level changes.",
       "Soft lines preserved, loud lines controlled.",
       "Soft lines close to the floor may be expanded slightly.",
       expCharacter="Adaptive", expFloorOffset=12.0, limTransient=0.8)
preset(SG, "Live Vocal", "Streaming",
       "Live vocal microphone: hysteresis and hold against stage bleed, firm peaks.",
       "Stage vocal microphone (recorded live).",
       "Stage noise reduced between phrases.",
       "Loud stage bleed keeps the gate open.",
       gateThreshold=-42.0, gateHysteresis=9.0)
preset(SG, "Rap Vocal", "Broadcast",
       "Fast rap delivery: short hold, fast attack, adaptive hold learns the flow's gaps.",
       "Rap or spoken-word vocal.",
       "Tight between bars without chopping syllables.",
       "Breaths between bars are reduced.",
       gateHold=40.0, gateAttack=0.5, gatePreserve=0.6)
preset(SG, "Choir Section", "Transparent",
       "Choir section microphone: shallow, slow gate.",
       "Section or spot microphone in a choir.",
       "Quieter between phrases, natural hall decay.",
       "Hall decay is preserved by design.",
       gateRange=10.0, gateRelease=600.0)
preset(SG, "Jazz Vocal", "Singing",
       "Jazz vocal with room: long tails, gentle settings.",
       "Jazz vocal recorded with a band.",
       "Phrasing and room preserved.",
       "Band bleed remains during singing.",
       gateRange=14.0, gatePreserve=0.9)
preset(SG, "Pop Lead", "Vocal Cleanup",
       "Modern pop lead: clean gaps, transparent peaks.",
       "Pop lead vocal.",
       "Clean, modern, controlled.",
       "None specific.",
       gateRange=34.0, gatePreserve=0.7)
preset(SG, "Breathy Vocal", "Singing",
       "Breath is part of the sound: breath relief at maximum, preservation high.",
       "Breathy pop or folk vocal.",
       "Breaths stay audible, noise reduced elsewhere.",
       "Noise reduction is limited by design.",
       gateBreath=0.95, gateRange=18.0)
preset(SG, "Opera Voice", "Transparent",
       "Classical voice with huge dynamics and hall: minimal intervention, true-peak safety.",
       "Classical / opera vocal.",
       "Full dynamics preserved.",
       "Little noise reduction.",
       gateRange=8.0, limTransient=0.3)
preset(SG, "Vocal Stack", "Vocal Cleanup",
       "Many layered parts: tight gate keeps the sum of noises down.",
       "Layered harmony tracks.",
       "Cleaner stacks with less noise build-up.",
       "Soft entries may lose a few milliseconds of breath.",
       gateRange=40.0, gatePreserve=0.45)

# ------------------------------------------------------------------------------------------------
# GATE
for name, mode, desc, src, expd, lims, prm in [
    ("Gentle Gate", "Transparent", "Shallow, slow gate with full tail preservation.", "Any voice or instrument.",
     "Noise in pauses about 12 dB lower.", "Shallow by design.",
     dict(expOn=False, gateRange=12.0)),
    ("Fast Gate", "Instrumental", "Fast opening and closing for tight material.", "Percussive sources.",
     "Tight gating with lookahead-protected attacks.", "Can chop long decays (lower Preserve accordingly).",
     dict(gateAttack=0.2, gateRelease=60.0, gateHold=20.0, gatePreserve=0.2)),
    ("Vocal Tail Safe", "Singing", "Gate whose closing follows coherent decays down to the floor.", "Vocals with long endings.",
     "Endings never cut; gate closes once the decay meets the noise.", "Reverberant noise beds keep tails audible longer.",
     dict(expOn=False, gatePreserve=1.0, gateRange=30.0)),
    ("Strict Silence", "Broadcast", "Full mute in pauses with firm thresholds, for material that needs true silence between parts.", "Material that needs digital silence between parts.",
     "Pauses fully muted.", "Abrupt silences can sound unnatural; use Gate Floor for a bed instead.",
     dict(gateRange=90.0, gatePreserve=0.3, gateBreath=0.0, expOn=False)),
    ("Low Noise Floor", "Transparent", "Very low threshold for already clean recordings.", "Clean studio recordings.",
     "Only the quietest residual noise is gated.", "No effect on noisy material.",
     dict(gateThreshold=-70.0, gateRange=20.0, expOn=False)),
    ("Instrument Gate", "Instrumental", "General instrument gate with moderate tails.", "Instrument tracks with bleed.",
     "Bleed reduced between notes.", "Bleed louder than soft notes cannot be separated by level.", dict()),
    ("Drum Gate", "Transient Control", "Fast drum gate with lookahead so that hits keep their attack while bleed is removed.", "Drum close microphones.",
     "Clean hits, bleed reduced.", "Ghost notes close to the bleed level may be gated.", dict(limOn=False)),
    ("Guitar Gate", "Instrumental", "Amp noise gate for guitar with sustain-friendly release.", "Electric guitar amp microphone or DI.",
     "Amp hiss removed between phrases, sustain preserved.", "Very long sustains near the floor fade with the gate.",
     dict(gateThreshold=-55.0, gateRelease=200.0, gatePreserve=0.6, scHpf=80.0)),
    ("Kick Gate", "Transient Control", "Kick-drum gate keyed on low frequencies.", "Kick drum close microphone.",
     "Kick isolated from snare and cymbal bleed.", "Bleed with strong low end may open the gate.",
     dict(scLpf=150.0, gateRelease=100.0, limOn=False)),
    ("Snare Gate", "Transient Control", "Snare gate with hi-hat bleed kept out by the detector filters.", "Snare top microphone.",
     "Clean snare hits.", "Ghost notes may need a lower threshold.",
     dict(scHpf=150.0, scLpf=8000.0, gateRelease=120.0, limOn=False)),
    ("Tom Gate", "Transient Control", "Long-ringing toms: longer release, preservation higher.", "Tom microphones.",
     "Toms ring out, silence between fills.", "Sympathetic resonance from the kick is gated.",
     dict(gateRelease=250.0, gatePreserve=0.6, limOn=False)),
    ("Hi-Hat Cleanup", "Transient Control", "Hi-hat microphone: detector keyed above 2 kHz.", "Hi-hat microphone.",
     "Snare bleed reduced between hats.", "Open hats decay through the release.",
     dict(scHpf=2000.0, gateRange=24.0, limOn=False)),
    ("Bass Amp Gate", "Instrumental", "Bass amp hum and hiss gate with slow release for low notes.", "Bass amp microphone or DI.",
     "Noise removed between notes, low notes not chopped (release longer than 10 bass periods).",
     "Very slow-decaying notes fade with the gate.",
     dict(gateRelease=250.0, scHpf=20.0, gateDetector="Hybrid")),
    ("Floor-Target Gate", "Podcast", "Gate that attenuates the noise only down to a constant room-tone bed.", "Dialogue edits that need consistent room tone.",
     "Noise bed held near -72 dBFS instead of dropping to silence.", "Depends on the floor estimate (engineering view).",
     dict(gateFloor=-72.0, gateRange=60.0, expOn=False)),
]:
    preset(GT, name, mode, desc, src, expd, lims, **prm)

# ------------------------------------------------------------------------------------------------
# EXPANSION
for name, mode, desc, src, expd, lims, prm in [
    ("Gentle Expansion", "Transparent", "1.5:1 expansion below the threshold, wide knee.", "Any voice.",
     "Low-level noise slightly reduced, very natural.", "Small reduction by design.",
     dict(gateOn=False, expCharacter="Gentle", expRange=8.0)),
    ("Natural Expansion", "Vocal Cleanup", "Moderate expansion with adaptive release on tails.", "Spoken voice.",
     "Room noise reduced, decays natural.", "None specific.",
     dict(gateOn=False, expCharacter="Moderate", expRange=15.0)),
    ("Studio Expansion", "Vocal Cleanup", "Custom 2:1 expansion with a 6 dB knee, tuned for studio vocals with a low floor.", "Studio vocal.",
     "Clean low-level passages.", "None specific.",
     dict(gateOn=False, expCharacter="Custom", expRatio=2.0, expKnee=6.0, expRange=18.0)),
    ("Strong Expansion", "Broadcast", "Aggressive 5:1 downward expansion with a narrow knee for strong noise reduction.", "Noisy recordings.",
     "Strong noise reduction between words.", "Soft words near the threshold are reduced too.",
     dict(gateOn=False, expCharacter="Aggressive", expRange=30.0)),
    ("Room Control", "Vocal Cleanup", "Expansion that shortens room decay after phrases.", "Voice in a live room.",
     "Room decay shortened, words intact.", "Reverberation inside words remains.",
     dict(gateOn=False, expCharacter="Moderate", expRange=20.0, expRelease=100.0, expAdaptiveRelease=0.3)),
    ("Background Reduction", "Streaming", "Floor-relative expansion that follows changing backgrounds.", "Changing noisy environments.",
     "Background reduced as it changes.", "Backgrounds within ~10 dB of speech cannot be separated.",
     dict(gateOn=False, expCharacter="Adaptive", expFloorOffset=9.0, expRange=20.0)),
    ("Breath-Friendly Expansion", "Singing", "Gentle expansion that keeps breaths audible.", "Vocals where breath matters.",
     "Noise reduced, breaths kept.", "Limited reduction.",
     dict(gateOn=False, expCharacter="Gentle", expRange=10.0, expAdaptiveRelease=0.8)),
    ("Adaptive Floor Expansion", "Podcast", "Threshold and ratio follow the tracked floor (Dynamic Floor Management).", "Speech with varying noise.",
     "Constant noise reduction even as the floor moves.", "Needs pauses for the floor estimate (watch the confidence).",
     dict(gateOn=False, expCharacter="Adaptive", expFloorOffset=10.0, expRange=18.0)),
    ("Bleed Reduction", "Instrumental", "Expansion for microphone bleed in multi-track sessions.", "Close microphones with bleed.",
     "Bleed lowered without gating artefacts.", "Bleed louder than the source cannot be reduced.",
     dict(gateOn=False, expOn=True, expCharacter="Moderate", expThreshold=-40.0, expRange=18.0)),
    ("Reverb Tail Tamer", "Vocal Cleanup", "Faster expansion release to tame long reverb tails.", "Reverberant recordings.",
     "Tails shortened.", "Overuse makes rooms sound unnatural.",
     dict(gateOn=False, expCharacter="Custom", expRatio=3.0, expRelease=80.0, expAdaptiveRelease=0.1, expRange=20.0)),
    ("Hum Bed Reduction", "Broadcast", "Expansion with the detector filtered above the hum.", "Recordings with hum.",
     "Hum lowered in pauses.", "Hum during speech remains.",
     dict(gateOn=False, scHpf=250.0, expCharacter="Adaptive", expRange=18.0)),
    ("Overhead Expansion", "Instrumental", "Gentle expansion for drum overheads or room microphones.", "Overheads, room microphones.",
     "Cymbal decays natural, low-level wash reduced.", "Shallow by design.",
     dict(gateOn=False, expOn=True, expCharacter="Gentle", expThreshold=-38.0, expRange=10.0)),
]:
    preset(EX, name, mode, desc, src, expd, lims, **prm)

# ------------------------------------------------------------------------------------------------
# LIMITING
for name, mode, desc, src, expd, lims, prm in [
    ("Transparent Peak Protection", "Transparent", "True-peak safety at -1 dBTP with minimal audible action.", "Any material.",
     "Only overs are touched.", "No loudness increase by design.",
     dict(gateOn=False, expOn=False, limCeiling=-1.0, limThreshold=-1.0)),
    ("Vocal Peak Control", "Vocal Cleanup", "Peak control for vocals with transient awareness.", "Vocal tracks.",
     "Peaks contained at -1 dBTP without dulling consonants.", "Heavy drive will be audible.",
     dict(gateOn=False, expOn=False, limInput=3.0)),
    ("Broadcast Peak Safety", "Broadcast", "True-peak ceiling at -2 dBTP, leaving headroom for broadcast chains and lossy codecs.", "Broadcast deliverables.",
     "True peaks at or below -2 dBTP.", "Loudness normalisation is not performed.",
     dict(gateOn=False, expOn=False, limCeiling=-2.0, limThreshold=-2.0, limInput=0.0)),
    ("Fast Transient Control", "Transient Control", "Fast limiting with full transient awareness: short attack window and release for brief peaks.", "Percussive material.",
     "Transients controlled with short attack windows.", "Distortion can appear with very heavy drive.",
     dict(gateOn=False, expOn=False, limSoftClip=0.0)),
    ("Soft Limiting", "Transparent", "Soft limiting that starts at -6 dBFS and approaches the ceiling smoothly (tanh curve).", "Dense mixes, buses.",
     "Gradual, gentle limiting.", "Starts acting below the ceiling by design.",
     dict(gateOn=False, expOn=False, limThreshold=-6.0, limCeiling=-1.0, limRelease=150.0)),
    ("True Peak Safety", "Transparent", "True-peak limiting at -1 dBTP with 8x inter-sample peak detection for maximum accuracy.", "Masters and stems for streaming.",
     "Inter-sample peaks controlled.", "Adds latency (8x detection).",
     dict(gateOn=False, expOn=False, limOversampling="8x")),
    ("Strong Peak Control", "Broadcast", "Strong limiting with soft clip for density.", "Loud material.",
     "Dense, controlled peaks.", "Audible on sustained loud passages.",
     dict(gateOn=False, expOn=False, limInput=6.0, limSoftClip=0.4)),
    ("Streaming -1 dBTP", "Transparent", "Ceiling for streaming platforms at -1 dBTP.", "Streaming deliverables.",
     "True peaks at -1 dBTP.", "No loudness normalisation.",
     dict(gateOn=False, expOn=False, limCeiling=-1.0)),
    ("Broadcast -2 dBTP", "Broadcast", "Hard true-peak ceiling at -2 dBTP for codec headroom, no drive, transparent otherwise.", "Broadcast or lossy delivery.",
     "True peaks at -2 dBTP.", "No loudness normalisation.",
     dict(gateOn=False, expOn=False, limCeiling=-2.0, limThreshold=-2.0, limInput=0.0)),
    ("Podcast Loudness Safety", "Podcast", "Drive plus soft limiting for spoken word.", "Podcast mix.",
     "Fuller level with peaks at -1 dBTP.", "Drive raises noise too.",
     dict(gateOn=False, expOn=False, limInput=4.0, limThreshold=-4.0)),
    ("Soft Clip Safety", "Broadcast", "Soft clipper shaves the fastest transients before the limiter.", "Dense material.",
     "Less limiter pumping on transients.", "Adds harmonics on clipped transients.",
     dict(gateOn=False, expOn=False, limSoftClip=0.5, limInput=3.0)),
    ("Drum Bus Limiter", "Transient Control", "Drum bus peak control with fast release.", "Drum bus.",
     "Punch kept, peaks controlled.", "Heavy drive flattens hits.",
     dict(gateOn=False, expOn=False, limInput=4.0, limRelease=30.0)),
    ("Gentle Sustain Limiter", "Transparent", "Slow, sustain-friendly release with low transient awareness: no pumping on held notes.", "Pads, strings, sustained vocals.",
     "No pumping on sustained notes.", "Slow recovery after peaks.",
     dict(gateOn=False, expOn=False, limRelease=300.0, limTransient=0.2)),
    ("Click Protection", "Transient Control", "Catches isolated clicks with a short window.", "Material with occasional clicks.",
     "Clicks caught at the ceiling.", "Does not remove clicks, only limits their peak.",
     dict(gateOn=False, expOn=False, limLookahead=0.5, limTransient=1.0)),
]:
    preset(LM, name, mode, desc, src, expd, lims, **prm)

# ------------------------------------------------------------------------------------------------
# COMBINED PROCESSING
for name, mode, desc, src, expd, lims, prm in [
    ("Complete Vocal Cleanup", "Vocal Cleanup", "Gate, expander and limiter coordinated for vocal cleanup.", "Vocal recordings.",
     "Clean pauses, natural tails, safe peaks.", "Needs a usable signal-to-noise ratio.", dict()),
    ("Podcast Complete", "Podcast", "Full podcast chain: preserved breaths, adaptive floor, -1 dBTP.", "Podcast voice.",
     "Broadcast-ready spoken word.", "Two hosts on one microphone need adjustments.", dict(limInput=2.0)),
    ("Broadcast Complete", "Broadcast", "Consistent broadcast chain with soft limiting.", "Broadcast speech.",
     "Tight, consistent, safe.", "Can feel tight on intimate material.", dict()),
    ("Studio Vocal Control", "Vocal Cleanup", "Studio vocal control with adaptive expansion.", "Studio vocal.",
     "Clean, controlled vocal.", "None specific.", dict(expCharacter="Adaptive")),
    ("Singing Protection", "Singing", "Protects tails and breaths, controls peaks.", "Sung vocal.",
     "Natural singing with safe peaks.", "Limited noise reduction.", dict()),
    ("Noise and Peak Control", "Streaming", "Noise and peaks in one: adaptive floor and firm limiter.", "Noisy spoken material.",
     "Cleaner pauses, controlled peaks.", "Strong noise remains under the voice.", dict()),
    ("Natural Dialogue", "Podcast", "Dialogue with natural pauses and breath.", "Dialogue tracks.",
     "Natural, clean dialogue.", "None specific.", dict(gateRange=20.0)),
    ("Professional Streaming", "Streaming", "Complete live-stream voice chain: adaptive floor tracking, preserved tails, firm -1 dBTP limiting.", "Streamer microphone.",
     "Clean, consistent, safe stream voice.", "Game audio bleed is treated as signal.", dict()),
    ("Voice-Over Complete", "Broadcast", "Complete voice-over chain: deep gate in pauses, moderate expansion and soft-knee peak control.", "Voice-over.",
     "Clean, controlled VO.", "None specific.", dict(gateRange=42.0)),
    ("Audiobook Complete", "Podcast", "Audiobook chain with consistent room-tone bed.", "Audiobook.",
     "Even pauses with a constant bed, -1 dBTP.", "Floor target depends on the floor estimate.", dict(gateFloor=-74.0, gateRange=40.0)),
    ("Live Stream Complete", "Streaming", "Live chain for variable rooms and distance.", "Live voice.",
     "Adapts to changing background.", "Non-stationary noise cannot be separated by level.", dict(expFloorOffset=11.0)),
    ("Interview Complete", "Podcast", "Complete interview chain for one speaker track: preserved endings, adaptive floor, safe peaks.", "Interview tracks.",
     "Clean speaker tracks.", "Crosstalk opens the gate.", dict(gateHysteresis=8.0)),
    ("Home Studio Complete", "Vocal Cleanup", "Home studio chain: adaptive floor expansion, preserved tails and safe peaks for untreated rooms.", "Home recordings.",
     "Cleaner home recordings.", "Room reverberation is only shortened.", dict(expCharacter="Adaptive", expFloorOffset=9.0)),
    ("Rap Vocal Complete", "Broadcast", "Rap vocal chain: tight gate, dense peaks.", "Rap vocal.",
     "Tight, dense, controlled.", "Breaths reduced.", dict(gateHold=40.0, limSoftClip=0.25)),
    ("Choir Complete", "Transparent", "Choir microphone chain with minimal intervention: shallow, slow gate and true-peak safety.", "Choir microphones.",
     "Natural choir, safe peaks.", "Little noise reduction.", dict(gateRange=10.0)),
    ("Transparent Complete", "Transparent", "All three modules at their gentlest settings for near-inaudible cleanup and protection.", "Any source.",
     "Barely audible cleanup and protection.", "Small effect by design.", dict()),
]:
    preset(CB, name, mode, desc, src, expd, lims, **prm)

# ------------------------------------------------------------------------------------------------
# INSTRUMENTS
for name, desc, src, prm in [
    ("Acoustic Guitar", "Gentle gate with long release for ringing strings.", "Acoustic guitar microphone.",
     dict(gateThreshold=-55.0, gateRelease=300.0, gatePreserve=0.7, expOn=True, expCharacter="Gentle", expRange=8.0)),
    ("Electric Guitar Amp", "Amp hiss gate with the detector keyed above the low end so palm mutes do not chatter.", "Guitar amp microphone.",
     dict(gateThreshold=-52.0, gateRelease=150.0, scHpf=100.0)),
    ("Bass DI", "DI noise gate with a slow release that never closes faster than about ten bass periods.", "Bass DI.", dict(gateThreshold=-56.0, gateRelease=250.0, scHpf=20.0)),
    ("Piano", "Shallow gate, long release, high preservation for sustain.", "Piano microphones.",
     dict(gateRange=14.0, gateRelease=600.0, gatePreserve=0.9)),
    ("Strings Section", "Gentle expansion of the noise floor between phrases.", "String section microphones.",
     dict(gateOn=False, expOn=True, expCharacter="Gentle", expThreshold=-50.0, expRange=10.0)),
    ("Brass", "Gate for brass close microphones with bleed control.", "Brass microphones.",
     dict(gateThreshold=-45.0, gateRelease=150.0)),
    ("Woodwinds", "Gentle gate for woodwinds with key-noise preservation.", "Woodwind microphones.",
     dict(gateRange=16.0, gatePreserve=0.7)),
    ("Synth Pad Gate", "Removes hiss between pad notes, very slow release.", "Synthesizer outputs.",
     dict(gateThreshold=-60.0, gateRelease=800.0)),
    ("Percussion", "Fast peak-detector gate for hand percussion with short release between hits.", "Percussion microphones.",
     dict(gateAttack=0.2, gateRelease=80.0, gateDetector="Peak")),
    ("Room Mic Gate", "Gentle gate for room microphones between sections.", "Room microphones.",
     dict(gateRange=12.0, gateRelease=500.0, gatePreserve=0.9)),
    ("Organ", "Leslie/organ noise reduction with slow release.", "Organ microphones.",
     dict(gateRange=18.0, gateRelease=400.0)),
    ("Harp and Plucked", "Ringing plucked strings: decays followed to the floor.", "Harp, harpsichord, plucked strings.",
     dict(gatePreserve=1.0, gateRelease=400.0, gateRange=20.0)),
]:
    preset(IN, name, "Instrumental", desc, src, "Noise between notes reduced; note decays preserved.",
           "Bleed louder than the instrument's softest notes cannot be separated by level.", **prm)

# ------------------------------------------------------------------------------------------------
# STREAMING AND LIVE
for name, mode, desc, src, prm in [
    ("Gaming Stream", "Streaming", "Voice over gaming: keyboard-friendly hysteresis, adaptive floor.", "Streamer microphone while gaming.",
     dict(gateHysteresis=9.0, scHpf=150.0)),
    ("Just Chatting", "Streaming", "Relaxed talking stream: natural breaths, gentle settings.", "Talk stream microphone.",
     dict(gateRange=22.0, gateBreath=0.5)),
    ("Live Music Stream", "Singing", "Live music stream: singing protection with true-peak safety.", "Live vocal on stream.",
     dict(gateRange=16.0)),
    ("Webinar", "Broadcast", "Webinar presenter: clean pauses, firm peaks.", "Presenter microphone.",
     dict(gateRange=30.0)),
    ("Conference Room", "Streaming", "Conference-room microphone: floor tracking for HVAC and chatter.", "Table microphone in a meeting room.",
     dict(gateRange=18.0, expFloorOffset=12.0)),
    ("Live Stage Vocal", "Streaming", "Stage vocal recording: bleed-resistant hysteresis and hold.", "Stage vocal microphone.",
     dict(gateThreshold=-40.0, gateHysteresis=10.0)),
    ("Church Speech", "Podcast", "Speech in a reverberant hall: tails preserved, shallow gate.", "Pulpit or lectern microphone.",
     dict(gateRange=14.0, gatePreserve=0.9)),
    ("Lecture Hall", "Podcast", "Lecturer microphone: adaptive floor for audience noise.", "Lecture microphone.",
     dict(gateRange=20.0, expFloorOffset=11.0)),
]:
    preset(SL, name, mode, desc, src, "Clean voice for live delivery with protected peaks.",
           "Audience or game noise above the threshold is treated as signal.", **prm)

# ------------------------------------------------------------------------------------------------
# STEREO AND SPECIAL
preset(ST, "Stereo Room Mics", "Transparent", "Fully linked stereo gating keeps the image stable.", "Stereo room or overhead pair.",
       "Identical gains on both channels: no image shift.", "Independent sources per side need partial linking.",
       stereoLink=1.0, gateRange=12.0)
preset(ST, "Dual-Mono Guests", "Podcast", "Unlinked detection for two independent voices on one stereo track.", "Two speakers recorded left/right.",
       "Each side gated by its own speaker.", "Image shifts by design; not for true stereo.", stereoLink=0.0, limLink=1.0)
preset(ST, "Partial Link Stereo", "Vocal Cleanup", "50 % detector link: each side reacts mostly to itself, image held together.", "Stereo vocal doubles.",
       "Balanced compromise between independence and image stability.", "Uneven noise between channels shows as small level differences.",
       stereoLink=0.5)
preset(ST, "External Key Gate", "Instrumental", "Gate driven by the external sidechain (route a key track to the sidechain input).", "Any track with a key signal.",
       "Opens with the key, e.g. a pad following a kick.", "Requires a host that supports sidechain routing.",
       gateThreshold=-40.0, gateRange=60.0, gatePreserve=0.0)
preset(ST, "Rhythmic Gate", "Transient Control", "Creative chopping effect: deep, fast, no preservation.", "Pads or sustained sounds with a key.",
       "Hard rhythmic gating.", "Not a cleanup preset.", gateRange=90.0, gateAttack=0.3, gateRelease=30.0, gateHold=10.0, gatePreserve=0.0, limOn=False)
preset(ST, "Gated Reverb Effect", "Transient Control", "Classic gated-reverb style on a reverb return: fast close after a hold.", "Reverb return on drums.",
       "Big reverb cut short after each hit.", "Effect preset, not for cleanup.", gateHold=180.0, gateRelease=40.0, gatePreserve=0.0, gateRange=70.0)
preset(ST, "Mono Compatibility Safe", "Transparent", "Linked limiter at -1 dBTP for mono-summed delivery.", "Stereo material checked in mono.",
       "Peaks safe also after mono summing of correlated channels.", "Out-of-phase content behaves differently in mono.",
       gateOn=False, expOn=False, limLink=1.0, limCeiling=-1.5)
preset(ST, "Detector Listen Setup", "Vocal Cleanup", "Starting point for tuning the sidechain filters (switch SC LISTEN on to hear the detector).", "Any.",
       "Helps set SC HPF/LPF so that only the wanted signal drives the gate.", "SC LISTEN is not stored in presets; switch it on manually.",
       scHpf=120.0, scLpf=8000.0)


# ------------------------------------------------------------------------------------------------
# v0.2 FEATURES
preset(ST, "Voice-Over Ducking (External Key)", "Podcast",
       "Duck mode: the music on this track dips by 10 dB while the voice on the external sidechain speaks, and returns smoothly after its tails.",
       "Music or ambience bed; route the voice track to the sidechain input and set SC Source to External.",
       "Music 10 dB lower under every phrase, back to full level about half a second after the voice stops.",
       "Needs a host with sidechain routing; with SC Source on Internal the music ducks itself.",
       gateFunction="Duck", gateThreshold=-40.0, gateRange=10.0, gateAttack=20.0, gateHold=200.0, gateRelease=500.0,
       gateHysteresis=6.0, gatePreserve=0.6, gateBreath=0.0, expOn=False, scHpf=100.0)
preset(EX, "Dynamics Restoration (Upward)", "Transparent",
       "Upward expansion of the loudest moments: up to 6 dB more contrast for material that was compressed too hard.",
       "Over-compressed dialogue or vocal stems.",
       "Peaks and accents stand out again by up to 6 dB; the limiter keeps the ceiling.",
       "Cannot recreate dynamics that clipping destroyed; keep the range moderate on noisy material.",
       gateOn=False, expOn=True, expMode="Upward", expCharacter="Moderate", expThreshold=-24.0, expRange=6.0,
       expAttack=5.0, expRelease=120.0, limCeiling=-1.0, limThreshold=-1.0)
preset(ST, "M/S Room Cleanup", "Vocal Cleanup",
       "Mid/side detection: the side channel (room, spill) is gated on its own while the centred voice is gated only by itself.",
       "Stereo vocal or spoken-word recording with room noise mostly in the sides.",
       "Side noise drops in pauses and between words, the centre image stays stable.",
       "Not useful on mono material or on wide stereo sources that belong in the sides.",
       stereoMode="M/S", stereoLink=0.0, gateRange=24.0, gateThreshold=-50.0)
preset(GT, "Adaptive Threshold Gate", "Podcast",
       "The open threshold follows the tracked noise floor plus 15 dB, so the gate keeps working when the noise level changes.",
       "Recordings whose background changes (location audio, varying HVAC).",
       "Noise between phrases reduced by about 24 dB whatever its level, soft words still open the gate.",
       "Needs pauses for the floor to be learned; until then the threshold sits low and the gate stays open.",
       gateThreshMode="Adaptive", gateOffset=15.0, gateRange=24.0)
preset(VC, "Plosive-Proof Gate", "Vocal Cleanup",
       "Key EQ cuts 100 Hz on the detector so plosive thumps and handling noise do not open the gate; the audio itself is untouched.",
       "Close-miked voice with pops or stand noise.",
       "The gate opens on the voice, not on low-frequency thumps.",
       "Very low voices lose some detector sensitivity; reduce the cut if soft words start late.",
       scHpf=120.0, scBellFreq=100.0, scBellGain=-12.0, scBellQ=0.7)
preset(LM, "Dense Loudness Limiter", "Streaming",
       "Dense release style for loud delivery: fast recovery and short hold, true peak at -1 dBTP.",
       "Spoken-word or vocal stems that must reach streaming loudness (around -14 LUFS).",
       "Higher loudness than the default release, ceiling held at -1 dBTP.",
       "More distortion on bass-heavy material than the Clean or Smooth styles.",
       gateOn=False, expOn=False, limInput=6.0, limThreshold=-3.0, limCeiling=-1.0, limReleaseStyle="Dense")


# ------------------------------------------------------------------------------------------------
# v0.2 recalibration on real recordings (Analysis/Python/run_real_recordings.py, PTDB-TUG speech with
# pink noise at -70 / -62 / -54 dBFS): with an absolute threshold around -50 dBFS these presets gated
# the pauses at -70 dBFS (-20...-35 dB) but no longer at -62 dBFS, a floor their own descriptions
# include (-6...-12 dB, only the expander acting). Their gate now follows the tracked floor; the offset
# keeps the close threshold about 10 dB above the floor (above the noise's peak readings) and
# reproduces the original threshold at a -70 dBFS floor.
ADAPTIVE_GATE = {
    "Close Condenser Cleanup", "Computer Fan Noise", "Dynamic Microphone Cleanup", "Home Studio Cleanup",
    "Laptop Microphone Rescue", "Lavalier Cleanup", "Studio Vocal Cleanup", "USB Microphone Cleanup",
    "Untreated Room Tails",
    "Audiobook", "Deep Narration", "Field Interview", "Interview", "Intimate Dialogue", "Natural Podcast",
    "Panel Discussion", "Remote Conversation", "Solo Commentary", "Streaming Voice", "Video Call Guest",
    "Documentary Narration", "Explainer Video",
    "Conference Room", "Gaming Stream", "Just Chatting", "Lecture Hall", "Church Speech",
    "Complete Vocal Cleanup", "Home Studio Complete", "Interview Complete", "Live Stream Complete",
    "Natural Dialogue", "Noise and Peak Control", "Podcast Complete", "Professional Streaming",
    "Studio Vocal Control",
}
for _p in PRESETS:
    if _p["name"] in ADAPTIVE_GATE:
        _prm = _p["parameters"]
        _offset = float(max(16.0, float(_prm["gateHysteresis"]) + 10.0))
        _prm["gateThreshMode"] = "Adaptive"
        _prm["gateOffset"] = _offset
        _p["description"] += (f" The gate threshold follows the tracked noise floor (+{_offset:.0f} dB), so it keeps working "
                              f"when the noise is louder or quieter than expected.")
_missing = ADAPTIVE_GATE - {p["name"] for p in PRESETS}
assert not _missing, f"unknown presets in ADAPTIVE_GATE: {_missing}"


# ------------------------------------------------------------------------------------------------
# v0.3 FEATURES: Voice Focus (Analysis/Python/run_voice_gate.py, PTDB-TUG speakers held out from the
# tuning, clicks / thumps / rustle in the pauses over -60 dBFS room noise)
preset(PC, "Voice Focus Podcast", "Podcast",
       "Podcast chain whose gate listens for voicing: voiced syllables still open it, noises away from the voice (keyboard, "
       "mouse clicks, desk bumps, clothing rustle) need up to 18 dB more. Threshold follows the tracked floor (+16 dB).",
       "Spoken word with handling noise, typing or clicks between phrases.",
       "Measured on speakers held out from the tuning: those noises about 3.6 dB lower and the pause noise about 4.6 dB lower "
       "than the same preset at 0 % Voice Focus; voiced speech unchanged, word-initial consonants within 0.15 dB.",
       "Whispered or very breathy speech has little voicing and is gated harder; lower Voice Focus for it.",
       gateThreshMode="Adaptive", gateOffset=16.0, gateVoice=1.0, limInput=2.0)
preset(SL, "Keyboard and Click Rejection", "Streaming",
       "For streamers and video calls: full Voice Focus keeps typing, clicks and bumps between sentences down while the voice "
       "opens the gate as usual. Threshold follows the tracked floor (+16 dB).",
       "Headset or desk microphone next to a keyboard.",
       "Measured: clicks and bumps between sentences about 3.6 dB lower and the pause noise 4.3 dB lower than with Voice "
       "Focus at 0 %, and about half as many gate openings.",
       "Clicks during speech pass with the speech; very soft unvoiced word onsets (s, f, h) can lose a fraction of a dB.",
       gateThreshMode="Adaptive", gateOffset=16.0, gateVoice=1.0)


# ------------------------------------------------------------------------------------------------
# v0.4 NEURAL: the only presets that carry the switch of the neural gate, and with it a latency; those for monitoring also choose the
# latency mode Zero, or the modules behind the network would add 3.5 ms even while they are off (Source/Presets/PresetManager.h).
# Checked on the scenes of the exam (Analysis/Python/run_neural_exam.py --model Models/gate.zgn --as-is neural--).
NE = "Neural"
ALONE = {"gateOn": False, "expOn": False, "limOn": False, "lookahead": 0.0}  # nothing but the network
MONITOR = {**ALONE, "latencyMode": "Zero"}                                   # and no latency but its own
# Behind the network the pauses are so quiet that a threshold over the tracked floor lies far under every voice: the gate then closes
# the pauses for good and takes no word.
BEHIND = {"gateOn": True, "gateThreshMode": "Adaptive", "gateOffset": 18.0, "expCharacter": "Adaptive"}


def neural(mode, latency, reach, sens=0.0, under=1.0, breaths=1.0):
    return {"neuralMode": mode, "neuralLook": latency if mode == "Live" else "2.7 ms",
            "neuralQuality": latency if mode == "Studio" else "43 ms", "neuralRange": float(reach),
            "neuralSens": float(sens), "neuralUnder": float(under), "neuralBreath": float(breaths)}


preset(NE, "Neural Vocal Tracking", "Singing",
       "The network alone, LIVE with 2.7 ms: the singer hears a clean voice while recording. Moderate range, breaths untouched.",
       "Singer or speaker with headphones, in a room that is not silent.",
       "Fans, street and computer drop by up to 18 dB in the pauses and by about half of that under the voice. 128 samples of latency.",
       "Very high, nearly pure notes (whistle register, screams) can be taken for a beep: use Neural Screams and High Notes.",
       **MONITOR, **neural("Live", "2.7 ms", 18, 1.5, 0.7, 1.0))
preset(NE, "Neural Zero Latency", "Singing",
       "The network alone, LIVE with no latency at all: for monitoring through the plug-in when every sample counts.",
       "Live monitoring, small buffers, singers who are disturbed by any delay.",
       "Noise in the pauses down by up to 15 dB, 0 samples of latency.",
       "Without look-ahead sudden noises (clicks, doors) pass for a moment, and the voice changes a little more than with 2.7 ms.",
       **MONITOR, **neural("Live", "0 ms", 15, 1.0, 0.6, 1.0))
preset(NE, "Neural Stage Vocal", "Streaming",
       "LIVE with 1.3 ms for a stage microphone: the band, the hall and the monitors go down while nobody sings.",
       "Vocal microphone on stage or in a rehearsal room; for the network instruments are noise.",
       "Bleed between the phrases down by up to 24 dB, 64 samples of latency.",
       "Backing singers and an audience that sings along are voices too and pass. Leave the network off on instrument channels.",
       **MONITOR, **neural("Live", "1.3 ms", 24, 0.0, 1.0, 0.5))
preset(NE, "Neural Streaming Voice", "Streaming",
       "LIVE with 10.7 ms, and the gate behind it: keyboard, mouse, fans and room go, the voice stays; firm peaks for a stream.",
       "Desk microphone or headset beside a keyboard, live radio, video calls.",
       "Pauses close to silence, typing between the words far quieter, peaks at -1 dBTP.",
       "Clicks that fall into a word are only reduced. Game sound or music from loudspeakers counts as noise.",
       **BEHIND, **neural("Live", "10.7 ms", 40, 0.0, 1.0, 0.4))
preset(NE, "Neural Studio Vocal", "Singing",
       "STUDIO alone: a gate for every spectral line cleans a sung lead without touching its breaths or its tail.",
       "Recorded lead or backing vocal, for the mix.",
       "Room, preamplifier and headphone bleed down by up to 24 dB, also between the harmonics of held notes.",
       "43 ms of latency (the host compensates it). Very high, nearly pure notes can lose level: Neural Screams and High Notes.",
       **ALONE, **neural("Studio", "43 ms", 24, 1.5, 1.0, 1.0))
preset(NE, "Neural Podcast", "Podcast",
       "STUDIO with the gate behind it and the podcast limiter: a finished spoken track from an ordinary room.",
       "Podcast voice recorded at home or in an office.",
       "Quiet pauses, clean words, breaths softened, peaks at -1 dBTP.",
       "Everybody who talks is kept, also a person in the next room.",
       **BEHIND, **neural("Studio", "43 ms", 30, 0.0, 1.0, 0.6))
preset(NE, "Neural Audiobook", "Podcast",
       "STUDIO with a moderate range: an even, quiet bed under a long reading, breaths well down, peaks under -3 dBTP.",
       "Audiobook or e-learning narration.",
       "Noise floor lower by up to 20 dB and steady, breaths about two thirds of the way down, no gate that anybody could hear.",
       "Platforms ask for a loudness as well: check it on the meter and set it with Limiter Input.",
       **{**ALONE, "limOn": True, "lookahead": 1.5}, **neural("Studio", "43 ms", 20, 1.0, 1.0, 0.35), limThreshold=-3.0, limCeiling=-3.0)
preset(NE, "Neural Noisy Location", "Broadcast",
       "STUDIO with its longest look-ahead (85 ms), a stricter network and the gate behind it: for recordings that are nearly lost.",
       "Interview in the street, at a fair, in a car; loud air conditioning.",
       "The noise of the pauses all but disappears, also under the words much of it goes.",
       "The stricter network takes a little of the softest syllables. Wind on the capsule and overload cannot be repaired.",
       **BEHIND, **neural("Studio", "85 ms", 60, -2.0, 1.0, 0.3))
preset(NE, "Neural Room Tone Dialogue", "Transparent",
       "STUDIO with only 10 dB of range: the room stays a room, but quieter. For dialogue that has to match other takes.",
       "Film and video dialogue, documentary, several microphones in one room.",
       "Background 10 dB lower at most, the same in the pauses and under the words, no change of character.",
       "Too gentle for loud noise: use Neural Noisy Location.",
       **ALONE, **neural("Studio", "43 ms", 10, 1.0, 1.0, 1.0))
preset(NE, "Neural Whisper and ASMR", "Transparent",
       "STUDIO with a network that is slow to judge: whispers, breaths and mouth sounds stay, hiss goes.",
       "Whispered or very soft voice close to the microphone.",
       "Hiss down by up to 20 dB in the pauses, whispered words kept.",
       "Rustling clothes and soft touches are noise for the network: for sounds other than the voice use a lower range.",
       **ALONE, **neural("Studio", "43 ms", 20, 3.0, 0.8, 1.0))
preset(NE, "Neural Screams and High Notes", "Singing",
       "STUDIO with a small range and open thresholds: for voices that a network can mistake for a siren.",
       "Screamed vocals, whistle register, very high sopranos, children who shout.",
       "Noise down by up to 9 dB; whatever the network decides, a voice can never lose more than that.",
       "Less noise reduction than the other presets of this category, on purpose.",
       **ALONE, **neural("Studio", "43 ms", 9, 6.0, 0.6, 1.0))
preset(NE, "Neural Pauses Only", "Transparent",
       "STUDIO that works between the words and leaves the words alone: while somebody speaks the sound passes as it is.",
       "Voices whose tone must not change: finished dialogue, archive recordings.",
       "Pauses quieter by up to 30 dB, the voice itself untouched.",
       "The noise returns with every word: with loud noise this is audible, then raise Under voice.",
       **ALONE, **neural("Studio", "43 ms", 30, 1.0, 0.0, 1.0))


def slug(s: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", s.lower()).strip("-")


def main() -> None:
    names = [p["name"] for p in PRESETS]
    dup = {n for n in names if names.count(n) > 1}
    assert not dup, f"duplicate preset names: {dup}"
    short = [p['name'] for p in PRESETS if len(p['description']) < 40]
    assert not short, f"descriptions too short: {short}"
    if OUT.exists():
        shutil.rmtree(OUT)
    for p in PRESETS:
        folder = OUT / slug(p["category"])
        folder.mkdir(parents=True, exist_ok=True)
        doc = {"schema": "zygote-gate-preset", "schemaVersion": 1, "name": p["name"], "category": p["category"],
               "description": p["description"], "intendedSource": p["intendedSource"],
               "expectedBehavior": p["expectedBehavior"], "limitations": p["limitations"],
               "author": "ZygoteCode", "version": "1.0.0", "parameters": p["parameters"]}
        (folder / f"{slug(p['category'])}--{slug(p['name'])}.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    cats = {}
    for p in PRESETS:
        cats[p["category"]] = cats.get(p["category"], 0) + 1
    print(f"wrote {len(PRESETS)} presets:", ", ".join(f"{k} {v}" for k, v in cats.items()))


if __name__ == "__main__":
    main()
