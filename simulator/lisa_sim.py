#
# Update of the simulator done by LLM
# will check later the code and rewrite, but need a cheap sim right now
#
import math
import os
import threading

import nallely
import numpy as np
import sounddevice as sd
from nallely.lisa.lisa_pico import Lisa as BaseLisa

try:
    from scipy.signal import lfilter
except ImportError:  # the filter falls back to a Python loop
    lfilter = None

# Display information to check for the soundcard to select later
print(sd.query_devices())
print("Default output:", sd.default.device)


def interpolate(table, idx, phase):
    return table[idx] * (1 - phase) + table[idx + 1] * phase


RENDER_BLOCK = int(os.environ.get("LISA_SIM_RENDER_BLOCK", "1024"))
OUT_BLOCKSIZE = int(os.environ.get("LISA_SIM_BLOCKSIZE", "1024"))
assert RENDER_BLOCK % 32 == 0 and OUT_BLOCKSIZE % RENDER_BLOCK == 0

MAX_SNAPSHOTS = 16
LAP_TO_COMPLETE = 2
BLEND_K_MIN = 10
BLEND_K_MAX = 1500
U32 = 0xFFFFFFFF


def per_sim_block(coef):
    return 1 - (1 - coef) ** (RENDER_BLOCK // 32)


SVF_SMOOTH = 1 - (1 - 0.05) ** (RENDER_BLOCK / 256)  # 0.05 was tuned per 256 frames
SPREAD_SLEW = per_sim_block(0.05)
GAIN_SLEW = per_sim_block(0.1)
PAN_SLEW = per_sim_block(1 / 16)
SQRT2 = math.sqrt(2)
SINE = [math.sin(2 * math.pi * i / 256) for i in range(65)]


def trunc_div(a, b):
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


class Wavetable:
    """Port of LiveWavetable (src/wavetable_streaming.h).

    Without sluggish mode a table is a single buffer (frames[0]) that is read while
    it is written. With sluggish mode (snapshot, the default, circular mode only)
    each lap of the stream is kept as a frame, and the sound reads `render`, a
    crossfade between two frames. The state machine follows the firmware step by
    step so the two behave the same.
    """

    # shared by the 4 tables, as the static members of the firmware
    steps_per_fade = 300
    linear_step = 65536 // 300

    @classmethod
    def set_blend_k(cls, value):
        cls.steps_per_fade = min(max(value, BLEND_K_MIN), BLEND_K_MAX)
        cls.linear_step = 65536 // cls.steps_per_fade

    def __init__(self):
        self.lock = threading.Lock()
        self.frames = np.zeros((MAX_SNAPSHOTS, 257), dtype=np.int16)
        self.render = np.zeros(257, dtype=np.int16)
        self.hold = np.zeros(257, dtype=np.int16)
        self.write_pos = 0
        self.mode = "circular"
        self.freeze = False
        self.snapshot = True
        self.depth = 8
        self.direction = -1
        self.last_write_pos = 0
        self.last_write_value = 0
        self.reset()

    @property
    def sluggish(self):
        return self.snapshot and self.mode == "circular"

    def reset(self):
        with self.lock:
            self.frames.fill(0)
            self.render.fill(0)
            self.slew = 65535
            self.laps_written = 0
            self.laps_read = 0
            self.holding = False
            self.external_control = False
            self.dirty = False

    clear = reset

    def reset_write_pos(self):
        self.write_pos = 0

    def set_depth(self, depth):
        self.depth = min(max(depth, 2), MAX_SNAPSHOTS)

    def set_auto_blend(self, on):
        self.external_control = not on

    def write_frame(self):
        return (self.laps_written + 1) % self.depth

    def push_sample(self, value):
        if self.freeze:
            return
        with self.lock:
            sluggish = self.sluggish
            frame = self.frames[self.write_frame() if sluggish else 0]
            wp = self.write_pos
            match self.mode:
                case "manual":
                    frame[wp] = value
                    frame[wp + 1] = value
                    if wp == 0:
                        frame[256] = value
                case "manual_interpolated":
                    last = self.last_write_pos
                    span = abs(wp - last)
                    if span == 0:
                        frame[wp] = value
                    else:
                        diff = value - self.last_write_value
                        direction = 1 if wp > last else -1
                        t = last
                        while t != wp:
                            frame[t] = self.last_write_value + trunc_div(
                                diff * abs(t - last), span
                            )
                            if t == 0:
                                frame[256] = frame[0]
                            t = (t + direction) & 0xFF
                        frame[wp] = value
                        if wp == 0:
                            frame[256] = value
                    self.last_write_pos = wp
                    self.last_write_value = value
                case "scroll":
                    frame[:255] = frame[1:256]
                    frame[255] = value
                    frame[256] = frame[0]
                case _:
                    frame[wp] = value
                    if wp == 0:
                        frame[256] = value
                    wp += 1
                    if wp >= 256:
                        wp = 0
                        self.laps_written += 1
                    self.write_pos = wp
            if sluggish:
                self._refresh()

    def _refresh(self):
        if self.external_control:
            if (
                self.laps_written >= LAP_TO_COMPLETE
                and self.laps_read >= LAP_TO_COMPLETE
            ):
                self.dirty = True
            return
        if self.laps_written < LAP_TO_COMPLETE:
            return
        forward = self.direction < 0
        if self.laps_read == 0:
            self.laps_read = LAP_TO_COMPLETE if forward else self.laps_written - 1
            self.slew = 0

        depth = self.depth
        if forward:
            oldest = self.laps_written + (2 if self.holding else 3) - depth
        else:
            oldest = self.laps_written + 2 - depth
        if self.laps_read < oldest:
            self._jump_to(self.laps_written if forward else self.laps_written - 1)

        s = self.slew + Wavetable.linear_step
        if s >= 65535:
            if forward:
                if self.laps_read < self.laps_written:
                    self.laps_read += 1
                    self.holding = False
                    s = 0
                else:
                    s = 65535  # hold: waiting for new content
            else:
                oldest_safe = max(1, self.laps_written + 2 - depth)
                if self.laps_read > oldest_safe:
                    self.laps_read -= 1
                    self.holding = False
                else:
                    self._jump_to(self.laps_written - 1)
                s = 0
        self.slew = s
        self.dirty = True

    def _jump_to(self, target):
        self._compute_render()
        self.hold[:] = self.render
        self.holding = True
        self.laps_read = target
        self.slew = 0

    def _compute_render(self):
        cur_idx = self.laps_read % self.depth
        prev_idx = ((self.laps_read + self.direction) & U32) % self.depth
        prev = (self.hold if self.holding else self.frames[prev_idx]).astype(np.int64)
        cur = self.frames[cur_idx].astype(np.int64)
        self.render[:] = prev + (((cur - prev) * self.slew) >> 16)

    def set_blend_position(self, pos16):
        with self.lock:
            if not self.external_control or self.laps_written < LAP_TO_COMPLETE:
                return
            span = self.laps_written - 1  # segments between captured laps
            scaled = (pos16 * span) & U32  # uint32 in the firmware
            seg = scaled >> 16
            if seg >= span:
                seg = span - 1
                frac = 65535
            else:
                frac = scaled & 0xFFFF
            self.laps_read = LAP_TO_COMPLETE + seg
            self.holding = False
            self.slew = frac
            self._compute_render()

    def read_into(self, dst):
        """Flush the pending blend, then copy the table that is heard into dst."""
        with self.lock:
            if self.dirty:
                self.dirty = False
                self._compute_render()
            np.copyto(dst, self.render if self.sluggish else self.frames[0])


class Envelope:
    def __init__(self, voice):
        self.level = 0.0
        self.state = "idle"
        self.voice = voice

    def render(self, frames, attack_rate, release_rate):
        voice = self.voice
        steps = np.arange(1, frames + 1)
        if self.state == "attack":
            env = np.minimum(1.0, self.level + attack_rate * steps)
            if env[-1] >= 1.0:
                # just to skip the attack computation
                self.state = "sustain"
        elif self.state == "release":
            env = np.maximum(0.0, self.level - release_rate * steps)
            if env[-1] <= 0.0:
                self.state = "idle"
                voice.active = False
        else:
            env = np.full(frames, self.level)
        self.level = voice.env = float(env[-1])
        return env.astype(np.float32)


class Voice:
    def __init__(
        self,
    ):
        self.pitch = 0.0
        self.active = False
        self.age = 0
        self.env = 0.0
        self.velocity = 0.0
        self.secondary = False
        self.envelope = Envelope(self)
        self.phases = np.zeros(
            4
        )  # one phase per table (0..256), they drift with ratios
        self.interpolate = interpolate
        self.pos = 0.0  # stereo position, -1 (left) .. 1 (right)

    def render_envelope(self, frames, attack_rate, release_rate):
        return self.envelope.render(frames, attack_rate, release_rate)

    def render(self, weighted_waves, frames, sr, attack, release, detune):
        # compute phase increment from freq
        pitch = self.pitch
        if self.secondary:
            pitch += (detune - 0.5) * 100 * 1.28
        phase_inc = pitch / sr * 256.0
        waves, weights, levels, ratios, offsets = weighted_waves
        steps = np.arange(frames) * phase_inc
        phases = (
            self.phases[:, None] + ratios[:, None] * steps + offsets[:, None]
        ) % 256
        idx = phases.astype(np.int32)
        frac = phases - idx
        self.phases = (self.phases + frames * phase_inc * ratios) % 256

        interpolate = self.interpolate
        samples = (
            interpolate(waves[0], idx[0], frac[0]) * weights[0] * levels[0]
            + interpolate(waves[1], idx[1], frac[1]) * weights[1] * levels[1]
            + interpolate(waves[2], idx[2], frac[2]) * weights[2] * levels[2]
            + interpolate(waves[3], idx[3], frac[3]) * weights[3] * levels[3]
        )
        # envelope
        env = self.render_envelope(frames, attack, release)

        return samples * env * self.velocity


class VoicesPool:
    def __init__(self):
        self.voices = [
            Voice(),
            Voice(),
            Voice(),
            Voice(),
            Voice(),
            Voice(),
            Voice(),
            Voice(),
        ]
        self.ages = 0
        self.spread_mode = 0  # 0 index, 1 note, 2 random, 3 ping-pong
        self._rng = 1
        self._pingpong = 1.0

    def place_voice(self, voice, pitch):
        if self.spread_mode == 1:
            note = round(69 + 12 * math.log2(pitch / 440.0))
            voice.pos = max(-1.0, min(1.0, (note - 60) / 24))
        elif self.spread_mode == 2:
            self._rng = (self._rng * 1664525 + 1013904223) & U32
            voice.pos = (self._rng >> 16) / 32768 - 1.0
        elif self.spread_mode == 3:
            self._pingpong = -self._pingpong
            voice.pos = self._pingpong

    def allocate_voice(self, midi_note, velocity, mode):
        pitch = 440.0 * 2 ** ((midi_note - 69) / 12.0)
        return getattr(self, f"allocate_{mode}_voice")(pitch, velocity)

    def find_free_voice(self, pitch):
        oldest = (self.voices[0], 0)
        for i, voice in enumerate(self.voices):
            if not voice.active and voice.pitch == pitch:
                return (voice, i)
            if not voice.active and voice.env == 0:
                return (voice, i)
            if voice.age < oldest[0].age:
                oldest = (voice, i)
        return oldest

    def setup_voice(self, voice, pitch, velocity):
        voice.envelope.state = "attack"
        voice.pitch = pitch
        voice.active = True
        voice.env = 0.0
        voice.secondary = False
        voice.velocity = velocity / 127.0
        self.ages += 1
        voice.age = self.ages
        return voice

    def allocate_poly_voice(self, pitch, velocity):
        # allocates the oldest voice
        voice, _ = self.find_free_voice(pitch)
        self.place_voice(voice, pitch)
        return self.setup_voice(voice, pitch, velocity)

    def allocate_unison_voice(self, pitch, velocity):
        # find the oldest voice and its neigboor
        voice, i = self.find_free_voice(pitch)
        # we ensure we get a correct pair in case of voice stealing
        i = min(i, len(self.voices) - 2)
        voice = self.setup_voice(voice, pitch, velocity)
        voice2 = self.setup_voice(self.voices[i + 1], pitch, velocity)
        voice2.secondary = True
        self.place_voice(voice, pitch)
        voice2.pos = voice.pos
        return voice

    def allocate_mono_voice(self, pitch, velocity):
        voice = self.voices[0]
        self.place_voice(voice, pitch)
        voice.envelope.state = "attack"
        voice.pitch = pitch
        voice.active = True
        voice.velocity = velocity / 127.0
        return voice

    def deallocate_voice(self, midi_note, velocity, mode):
        pitch = 440.0 * 2 ** ((midi_note - 69) / 12.0)
        return getattr(self, f"deallocate_{mode}_voice")(pitch, velocity)

    def deallocate_poly_voice(self, pitch, velocity):
        voice = next((v for v in self.voices if v.pitch == pitch), None)
        if not voice:
            return None
        voice.active = False
        voice.envelope.state = "release"
        return voice

    def deallocate_unison_voice(self, pitch, velocity):
        voice, i = next(
            ((v, i) for i, v in enumerate(self.voices) if v.pitch == pitch), (None, -1)
        )
        if not voice:
            return None
        voice.active = False
        voice.envelope.state = "release"
        voice2 = self.voices[i + 1]
        voice2.active = False
        voice2.envelope.state = "release"

    def deallocate_mono_voice(self, _, velocity):
        voice = self.voices[0]
        voice.active = False
        voice.envelope.state = "release"
        return voice

    def disable_all(self):
        for voice in self.voices:
            voice.active = False
            voice.secondary = False
            voice.age = self.ages
            voice.envelope.state = "release"
            # voice.env = 0.0

    def __iter__(self):
        return iter(self.voices)

    def __len__(self):
        return len(self.voices)

    def __getitem__(self, i):
        return self.voices[i]


class SVF:
    def __init__(self):
        self.lp = 0.0
        self.bp = 0.0
        self.cutoff = 0.95
        self.cutoff_current = 0.95
        self.resonance = 0.5
        self.resonance_current = 0.5
        self._mix_buf = np.zeros(RENDER_BLOCK, dtype=np.float32)

    def render(self, samples, mode="lowpass"):
        if not np.isfinite(self.lp) or not np.isfinite(self.bp):
            self.lp = 0.0
            self.bp = 0.0
        # appy smoothing to avoid plops
        self.resonance_current += SVF_SMOOTH * (self.resonance - self.resonance_current)
        self.cutoff_current += SVF_SMOOTH * (self.cutoff - self.cutoff_current)
        f = 2.0 * np.sin(np.pi * np.clip(self.cutoff_current, 0.0, 0.95) / 2.0)
        q = max(0.01, 1.0 - self.resonance_current)
        f = min(f, 0.95 * 2 / (1 + q))

        samples = samples.astype(np.float64)
        if lfilter is not None and f > 1e-4:
            res, lp, bp = self._render_lfilter(samples, f, q, mode)
        else:
            res, lp, bp = self._render_loop(samples, f, q, mode)
        self.lp = max(-1e6, min(float(lp), 1e6))
        self.bp = max(-1e6, min(float(bp), 1e6))
        out = self._mix_buf
        out[: len(res)] = res
        np.nan_to_num(out, copy=False, posinf=1e6, neginf=-1e6)
        return out

    def _render_lfilter(self, samples, f, q, mode):
        # Within a block f and q are constant, so the update
        #   lp' = lp + f*bp ;  bp' = bp + f*(s - lp' - q*bp)
        # is a linear filter. With c = 1 - f*f - f*q and det = c + f*f, the new
        # lp follows 1 - (1 + c) z^-1 + det z^-2 with numerator f*f z^-1.
        c = 1.0 - f * f - f * q
        det = c + f * f
        lp, bp = self.lp, self.bp
        # in lfilter's transposed form the state is [lp + f*bp, -det*lp]
        lows, _ = lfilter(
            (0.0, f * f, 0.0),
            (1.0, -(1.0 + c), det),
            samples,
            zi=(lp + f * bp, -det * lp),
        )
        # the band state is the step of lp: lp' = lp + f*bp, so no second filter
        prev = np.concatenate(((lp,), lows[:-1]))
        bands_old = (lows - prev) / f
        bp_last = bands_old[-1] + f * (samples[-1] - lows[-1] - q * bands_old[-1])
        if mode == "lowpass":
            res = lows
        elif mode == "highpass":
            res = samples - lows - q * bands_old
        else:
            res = np.concatenate((bands_old[1:], (bp_last,)))
        return res, lows[-1], bp_last

    def _render_loop(self, samples, f, q, mode):
        lp, bp = self.lp, self.bp
        res = []
        push = res.append
        if mode == "lowpass":
            for sample in samples.tolist():
                lp += f * bp
                bp += f * (sample - lp - q * bp)
                push(lp)
        elif mode == "highpass":
            for sample in samples.tolist():
                lp += f * bp
                hp = sample - lp - q * bp
                bp += f * hp
                push(hp)
        else:
            for sample in samples.tolist():
                lp += f * bp
                bp += f * (sample - lp - q * bp)
                push(bp)
        return res, lp, bp


class LisaSim(BaseLisa):
    def __init__(self, *args, **kwargs):
        self.sr = 48000
        self.out_stream = sd.OutputStream(
            samplerate=self.sr,
            channels=2,
            dtype="int16",
            blocksize=OUT_BLOCKSIZE,
            latency="high",
            callback=self.audio_out,
            # device="WH-1000XM3",
            # device=17,
            # device="casque-112",
            # device="Focusrite Scarlett 6i6 Pro",
        )
        self.wavetables = [Wavetable(), Wavetable(), Wavetable(), Wavetable()]
        self.voices_pool = VoicesPool()
        self.svf_filter = SVF()
        self.svf_filter_r = SVF()
        self.filter_mode = "lowpass"
        self.w1, self.w2, self.w3, self.w4 = self.bilinear_mapping_weight_computation(
            0.5, 0.5
        )
        self.levels = [1.0] * 4
        self.ratios = np.ones(4)
        self.table_offsets = np.zeros(4)  # in table points (256 = one cycle)
        self.global_offset = 0.0
        self.gain, self.mastervol = 1.0, 1.0
        self.attack_rate = 1.0 / (0.01 * self.sr)
        self.release_rate = 1.0 / (0.3 * self.sr)
        self.detune = 0.8
        self.pan_target = 0.5
        self.pan_slew = 0.5
        self.pan_gains = (SINE[64 - 31], SINE[31])
        self._ramp = np.arange(1, RENDER_BLOCK + 1) / RENDER_BLOCK
        self.spread_target = 0.0
        self.spread_slew = 0.0
        self.gains_l = [1.0] * len(self.voices_pool)
        self.gains_r = [1.0] * len(self.voices_pool)
        self.wt_floats = [np.zeros(257, dtype=np.float32) for _ in range(4)]
        self._mix_buf = np.zeros(RENDER_BLOCK, dtype=np.float32)
        self._mix_buf_r = np.zeros(RENDER_BLOCK, dtype=np.float32)

        kwargs["autoconnect"] = False
        kwargs["device_name"] = "Lisa"
        super().__init__(*args, **kwargs)

        self.general.master_volume = 127
        self.general.gain = 127
        self.filter.cutoff = 50
        self.filter.resonance = 25

        self.out_stream.start()

    def audio_out(self, outdata, frames, time, status):
        if status:
            print(status)
        for start in range(0, frames, RENDER_BLOCK):
            self.render_block(outdata[start : start + RENDER_BLOCK])

    def render_block(self, outdata):
        frames = len(outdata)
        mix_l, mix_r = self._mix_buf, self._mix_buf_r
        mix_l.fill(0)
        mix_r.fill(0)
        self.update_stereo_gains()
        gains_l, gains_r = self.gains_l, self.gains_r
        gain = self.gain * self.mastervol
        attack = self.attack_rate
        release = self.release_rate
        wt_floats = self.wt_floats
        for table, dst in zip(self.wavetables, wt_floats):
            table.read_into(dst)
        wavetables = (wt_floats[0], wt_floats[1], wt_floats[2], wt_floats[3])
        weights = (self.w1, self.w2, self.w3, self.w4)
        levels = self.levels
        sr = self.sr
        detune = self.detune
        for i, voice in enumerate(self.voices_pool):
            if not voice.active and voice.env < 0.0001:
                continue

            samples = voice.render(
                (
                    wavetables,
                    weights,
                    levels,
                    self.ratios,
                    self.table_offsets + self.global_offset,
                ),
                frames,
                sr,
                attack,
                release,
                detune,
            )
            mix_l += samples * gains_l[i]
            mix_r += samples * gains_r[i]

        n = len(self.voices_pool)
        left = self.svf_filter.render(mix_l / n, self.filter_mode)
        right = self.svf_filter_r.render(mix_r / n, self.filter_mode)

        self.pan_slew += PAN_SLEW * (self.pan_target - self.pan_slew)
        idx = int(self.pan_slew * 63)
        # ramp from the previous block's gains to avoid a step at the block boundary
        gain_l, gain_r = SINE[64 - idx], SINE[idx]
        ramp = self._ramp[:frames]
        left = left * (self.pan_gains[0] + (gain_l - self.pan_gains[0]) * ramp)
        right = right * (self.pan_gains[1] + (gain_r - self.pan_gains[1]) * ramp)
        self.pan_gains = (gain_l, gain_r)

        # out
        left = np.clip(left * gain, -32768, 32767).astype(np.int16)
        right = np.clip(right * gain, -32768, 32767).astype(np.int16)
        outdata[:, 0] = left
        outdata[:, 1] = right

    def update_stereo_gains(self):
        self.spread_slew += SPREAD_SLEW * (self.spread_target - self.spread_slew)
        voices = self.voices_pool
        last = len(voices) - 1
        index_mode = voices.spread_mode == 0
        for i, voice in enumerate(voices):
            base = (2 * i - last) / last if index_mode else voice.pos
            idx = 32 + math.floor(base * self.spread_slew * 32 + 0.5)  # 0..64
            self.gains_l[i] += GAIN_SLEW * (SQRT2 * SINE[64 - idx] - self.gains_l[i])
            self.gains_r[i] += GAIN_SLEW * (SQRT2 * SINE[idx] - self.gains_r[i])

    def stop(self):
        self.out_stream.stop()
        self.out_stream.close()
        super().stop()

    def pitchwheel(self, pitch, channel=None):
        channel = channel if channel is not None else self.channel
        pitch = round(pitch)
        if pitch > 8191:
            pitch = 8191
        elif pitch < -8192:
            pitch = -8192
        if 0 <= channel <= 3:
            self.wavetables[channel].push_sample(pitch)
        elif 5 <= channel <= 8:  # ratio = 1 + raw / 1024, so -7 .. 9
            self.ratios[channel - 5] = 1 + pitch / 1024
        elif 9 <= channel <= 12:  # -0.5 .. +0.5 cycle
            self.table_offsets[channel - 9] = pitch / 16384 * 256

    def note_on(self, note, velocity=127 // 2, channel=None):
        channel = channel if channel is not None else self.channel
        note = round(note)
        if note > 127:
            note = 127
        elif note < 0:
            note = 0

        mode = str(self.general.voice_mode)
        self.voices_pool.allocate_voice(note, velocity, mode)

    def note_off(self, note, velocity=127 // 2, channel=None):
        channel = channel if channel is not None else self.channel
        note = round(note)
        if note > 127:
            note = 127
        elif note < 0:
            note = 0

        mode = str(self.general.voice_mode)
        self.voices_pool.deallocate_voice(note, velocity, mode)

    def control_change(self, control, value=0, channel=None, range=None):
        channel = channel if channel is not None else self.channel
        value = round(value)
        if value > 127:
            value = 127
        elif value < 0:
            value = 0
        self._update_state(control, value)

        if control == self.envelope.attack.parameter.cc_note:
            self.attack_rate = 1.0 / (max(0.001, value / 127.0 * 2.0) * 48000)
        elif control == self.envelope.release.parameter.cc_note:
            self.release_rate = 1.0 / (max(0.001, value / 127.0 * 2.0) * 48000)
        elif control == self.modulation.timbre.parameter.cc_note:
            self.bilinear_mapping_weight_computation(
                value / 127.0, self.modulation.color / 127.0
            )
        elif control == self.modulation.color.parameter.cc_note:
            self.bilinear_mapping_weight_computation(
                self.modulation.timbre / 127.0, value / 127.0
            )
        elif control == self.general.master_volume.parameter.cc_note:
            self.mastervol = value / 127.0
        elif control == self.general.gain.parameter.cc_note:
            self.gain = value / 10.0
        elif control == self.wavetable.freeze_all.parameter.cc_note:
            for table in self.wavetables:
                table.freeze = value >= 64
        elif (
            self.wavetable.freeze_wt1.parameter.cc_note
            <= control
            <= self.wavetable.freeze_wt4.parameter.cc_note
        ):
            i = self.wavetable.freeze_wt1.parameter.cc_note
            self.wavetables[control - i].freeze = value >= 64
        elif control == self.general.voice_mode.parameter.cc_note:
            self.voices_pool.disable_all()
        elif control == self.wavetable.sluggish_mode.parameter.cc_note:
            for table in self.wavetables:
                table.snapshot = value < 64  # < 64: on
        elif control == self.wavetable.slug_depth.parameter.cc_note:
            for table in self.wavetables:
                table.set_depth(value * 14 // 127 + 2)  # 2..16
        elif control == self.wavetable.auto_slug_factor.parameter.cc_note:
            for table in self.wavetables:
                table.set_auto_blend(value >= 64)
        elif control == self.wavetable.sluggish_factor.parameter.cc_note:
            Wavetable.set_blend_k(value * 1490 // 127 + BLEND_K_MIN)  # 10..1500
        elif control == self.wavetable.manual_slug_level.parameter.cc_note:
            for table in self.wavetables:
                table.set_blend_position(value * 65535 // 127)
        elif control == self.wavetable.auto_slug_direction.parameter.cc_note:
            for table in self.wavetables:
                table.direction = 1 if value >= 64 else -1
        elif control == self.general.detune.parameter.cc_note:
            self.detune = value / 127.0
        elif (
            self.wavetable.mode_wt1.parameter.cc_note
            <= control
            <= self.wavetable.mode_wt4.parameter.cc_note
        ):
            i = self.wavetable.mode_wt1.parameter.cc_note
            mode = self.wavetable.mode_wt1.parameter.map2accepted_values(value)
            self.wavetables[control - i].mode = mode
        elif (
            self.wavetable.index_wt1.parameter.cc_note
            <= control
            <= self.wavetable.index_wt4.parameter.cc_note
        ):
            i = self.wavetable.index_wt1.parameter.cc_note
            self.wavetables[control - i].write_pos = value * 2
        elif control == self.wavetable.reset_all_wt.parameter.cc_note:
            if value >= 64.0:
                for table in self.wavetables:
                    table.clear()
        elif control == self.wavetable.reset_all_write_idx.parameter.cc_note:
            if value >= 64.0:
                for table in self.wavetables:
                    table.reset_write_pos()
        elif (
            self.wavetable.level_table1.parameter.cc_note
            <= control
            <= self.wavetable.level_table4.parameter.cc_note
        ):
            i = self.wavetable.level_table1.parameter.cc_note
            self.levels[control - i] = value / 127.0
        elif control == self.filter.cutoff.parameter.cc_note:
            fc = 20.0 * (12000.0 / 20.0) ** (value / 127.0)
            self.svf_filter.cutoff = self.svf_filter_r.cutoff = fc / (self.sr / 2.0)
        elif control == self.filter.resonance.parameter.cc_note:
            self.svf_filter.resonance = self.svf_filter_r.resonance = value / 127.0
        elif control == self.filter.type.parameter.cc_note:
            self.filter_mode = self.filter.type.parameter.map2accepted_values(value)
        elif control == self.general.panning.parameter.cc_note:
            self.pan_target = value / 127.0
        elif control == self.wavetable.phase_offset.parameter.cc_note:
            self.global_offset = (value - 64) / 128 * 256
        elif control == self.general.spread.parameter.cc_note:
            self.spread_target = value / 127.0
        elif control == self.general.spread_mode.parameter.cc_note:
            self.voices_pool.spread_mode = min(value // 32, 3)

    def bilinear_mapping_weight_computation(self, x, y):
        x = 0.5 + (x - 0.5) * 0.5
        y = 0.5 + (y - 0.5) * 0.5

        x = x * x
        y = y * y

        inv_x = 1 - x
        inv_y = 1 - y

        self.w1 = inv_x * inv_y
        self.w2 = x * inv_y
        self.w3 = inv_x * y
        self.w4 = x * y
        return self.w1, self.w2, self.w3, self.w4

    def force_all_notes_off(self, times=1):
        self.voices_pool.disable_all()


TermuxLisa = LisaSim
