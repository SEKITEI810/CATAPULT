//! CATAPULT — a one-knob build-up effect built on the Ferritron framework.
//!
//! The DSP core is C++ (`../../src/endless_grin.h`, shared with the direct
//! CLAP/VST3 builds) behind a tiny C ABI (`ffi.cpp`); this crate is the
//! Ferritron shell: parameters, transport, tail reporting and the editor.

use ferritron::prelude::*;
use std::ffi::c_void;

mod ffi {
    use std::ffi::c_void;
    extern "C" {
        pub fn eg_create() -> *mut c_void;
        pub fn eg_destroy(p: *mut c_void);
        pub fn eg_prepare(p: *mut c_void, sample_rate: f64);
        pub fn eg_reset(p: *mut c_void);
        pub fn eg_set_params(
            p: *mut c_void,
            intensity: f64,
            preset: i32,
            output_db: f64,
            bpm: f64,
            mix: f64,
            space: f64,
            riser: f64,
            filter_amt: f64,
            low_keep: f64,
            level_match: i32,
            curve: i32,
            delay_sync: i32,
            direction: i32,
            freeze: i32,
        );
        pub fn eg_process(p: *mut c_void, left: *mut f32, right: *mut f32, frames: i32);
    }
}

/// Owning handle to the C++ engine. The engine is only ever touched from
/// `activate`/`reset`/`process` (`&mut self`), so sending the plugin
/// between threads is safe.
struct Engine(*mut c_void);
unsafe impl Send for Engine {}

impl Engine {
    fn new() -> Self {
        Engine(unsafe { ffi::eg_create() })
    }
    fn prepare(&mut self, sample_rate: f64) {
        unsafe { ffi::eg_prepare(self.0, sample_rate) }
    }
    fn reset(&mut self) {
        unsafe { ffi::eg_reset(self.0) }
    }
    #[allow(clippy::too_many_arguments)]
    fn set_params(
        &mut self,
        intensity: f64,
        preset: i32,
        output_db: f64,
        bpm: f64,
        mix: f64,
        space: f64,
        riser: f64,
        filter_amt: f64,
        low_keep: f64,
        level_match: i32,
        curve: i32,
        delay_sync: i32,
        direction: i32,
        freeze: i32,
    ) {
        unsafe {
            ffi::eg_set_params(
                self.0, intensity, preset, output_db, bpm, mix, space, riser, filter_amt,
                low_keep, level_match, curve, delay_sync, direction, freeze,
            )
        }
    }
    fn process(&mut self, left: &mut [f32], right: &mut [f32]) {
        debug_assert_eq!(left.len(), right.len());
        unsafe {
            ffi::eg_process(
                self.0,
                left.as_mut_ptr(),
                right.as_mut_ptr(),
                left.len() as i32,
            )
        }
    }
}

impl Drop for Engine {
    fn drop(&mut self) {
        unsafe { ffi::eg_destroy(self.0) }
    }
}

struct EndlessGrin {
    engine: Engine,
    sample_rate: f64,
    /// Last Intensity seen in `process`, for `tail()` (`&self` only).
    last_intensity: f32,
    /// Last Freeze state seen in `process`, for `tail()`.
    frozen: bool,
    /// Scratch for mono buses (the engine is stereo).
    mono_scratch: Vec<f32>,
}

impl Default for EndlessGrin {
    fn default() -> Self {
        EndlessGrin {
            engine: Engine::new(),
            sample_rate: 48_000.0,
            last_intensity: 0.0,
            frozen: false,
            mono_scratch: Vec::new(),
        }
    }
}

#[ferritron::plugin]
impl Process for EndlessGrin {
    fn activate(&mut self, setup: &Setup) {
        self.sample_rate = setup.sample_rate;
        self.engine.prepare(setup.sample_rate);
        self.mono_scratch = vec![0.0; setup.max_block_size];
    }

    fn reset(&mut self) {
        self.engine.reset();
    }

    fn tail(&self) -> Tail {
        // Above 0% the noise riser and Shepard tone generate sound from
        // silence, so the plugin must never sleep; at 0% it is a plain
        // passthrough and Ferritron's silence detection can take over.
        if self.last_intensity > 0.01 || self.frozen {
            Tail::Infinite
        } else {
            Tail::Auto
        }
    }

    fn process(&mut self, ctx: &mut Context) {
        let params = ctx.params();
        let intensity = params.intensity.value();
        self.last_intensity = intensity;
        self.frozen = params.freeze.index() != 0;
        let preset = params.preset.index() as i32;
        let output = params.output.value();
        let bpm = ctx.transport().tempo_or(150.0);
        self.engine.set_params(
            intensity as f64,
            preset,
            output as f64,
            bpm,
            params.mix.value() as f64,
            params.space.value() as f64,
            params.riser.value() as f64,
            params.filter.value() as f64,
            params.lowkeep.value() as f64,
            params.levelmatch.index() as i32,
            params.curve.index() as i32,
            params.delaysync.index() as i32,
            params.direction.index() as i32,
            params.freeze.index() as i32,
        );

        let io = ctx.io();
        let frames = io.frames();
        match io.num_channels() {
            0 => {}
            1 => {
                // Mono bus: run the stereo engine on a duplicated channel
                // and keep the left output.
                if self.mono_scratch.len() < frames {
                    self.mono_scratch.resize(frames, 0.0);
                }
                let (left, scratch) = {
                    let ch = io.channel_mut(0);
                    self.mono_scratch[..frames].copy_from_slice(ch);
                    // split the borrows: process via raw pointers into the
                    // channel and the scratch buffer
                    let l = ch.as_mut_ptr();
                    let r = self.mono_scratch.as_mut_ptr();
                    (l, r)
                };
                unsafe {
                    ffi::eg_process(self.engine.0, left, scratch, frames as i32);
                }
            }
            _ => {
                // Split the two channel borrows through raw pointers; the
                // channels are distinct buffers of `frames` samples.
                let left = io.channel_mut(0).as_mut_ptr();
                let right = io.channel_mut(1).as_mut_ptr();
                unsafe {
                    ffi::eg_process(self.engine.0, left, right, frames as i32);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use ferritron::testing::Harness;

    fn harness() -> Harness<EndlessGrin> {
        Harness::<EndlessGrin>::new(48_000.0, 4096)
    }

    fn sine(freq: f32, amp: f32, n: usize) -> Vec<f32> {
        (0..n)
            .map(|i| amp * (2.0 * std::f32::consts::PI * freq * i as f32 / 48_000.0).sin())
            .collect()
    }

    fn run(h: &mut Harness<EndlessGrin>, l: &mut [f32], r: &mut [f32]) {
        assert!(h.process(&mut [l, r]));
    }

    fn goertzel(v: &[f32], freq: f32) -> f32 {
        let w = 2.0 * std::f32::consts::PI * freq / 48_000.0;
        let coeff = 2.0 * w.cos();
        let (mut s1, mut s2) = (0.0f32, 0.0f32);
        for &x in v {
            let s0 = x + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        let power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        2.0 * power.max(0.0).sqrt() / v.len() as f32
    }

    #[test]
    fn zero_percent_is_bit_transparent() {
        let mut h = harness();
        h.set_param("intensity", 0.0);
        h.set_param("preset", 6.0);
        let input = sine(220.0, 0.5, 4096);
        let (mut l, mut r) = (input.clone(), input.clone());
        run(&mut h, &mut l, &mut r);
        assert_eq!(l, input, "0% must null exactly");
        assert_eq!(r, input);
    }

    #[test]
    fn full_intensity_removes_low_end() {
        let mut h = harness();
        h.set_param("preset", 6.0); // Breaking Point
        h.set_param("intensity", 100.0);
        // settle, then measure the 60 Hz bin (riser noise/shepard remain,
        // so broadband RMS is not the right measure)
        for _ in 0..2 {
            let (mut l, mut r) = (sine(60.0, 0.5, 48_000), sine(60.0, 0.5, 48_000));
            run(&mut h, &mut l, &mut r);
            if l.len() == 48_000 {
                let g = goertzel(&l[24_000..], 60.0);
                assert!(g < 0.02, "60 Hz gain should be < -28 dB, got {g}");
            }
        }
    }

    #[test]
    fn extreme_ducks_to_silence_at_110() {
        let mut h = harness();
        h.set_param("preset", 6.0);
        let rms_at = |h: &mut Harness<EndlessGrin>, pct: f64| {
            h.set_param("intensity", pct);
            let (mut l, mut r) = (sine(1000.0, 0.5, 48_000), sine(1000.0, 0.5, 48_000));
            run(h, &mut l, &mut r);
            let tail = &l[24_000..];
            (tail.iter().map(|x| x * x).sum::<f32>() / tail.len() as f32).sqrt()
        };
        let at100 = rms_at(&mut h, 100.0);
        let at110 = rms_at(&mut h, 110.0);
        assert!(at110 < at100 * 0.12, "110% RMS {at110} vs 100% {at100}");
    }

    #[test]
    fn noise_riser_generates_from_silence() {
        let mut h = harness();
        h.set_param("preset", 5.0); // Freefall
        h.set_param("intensity", 100.0);
        let (mut l, mut r) = (vec![0.0f32; 48_000], vec![0.0f32; 48_000]);
        run(&mut h, &mut l, &mut r);
        let tail = &l[24_000..];
        let rms = (tail.iter().map(|x| x * x).sum::<f32>() / tail.len() as f32).sqrt();
        assert!(rms > 0.01, "riser should be audible from silence, RMS {rms}");
    }

    #[test]
    fn state_roundtrip_and_preset_text() {
        let mut h = harness();
        h.set_param("intensity", 73.5);
        h.set_param("preset", 5.0);
        h.set_param("output", -3.0);
        h.set_param("mix", 80.0);
        h.set_param("space", 60.0);
        h.set_param("riser", 40.0);
        h.set_param("filter", 70.0);
        h.set_param("lowkeep", 25.0);
        h.set_param("curve", 2.0);
        h.set_param("delaysync", 2.0);
        h.set_param("direction", 1.0);
        assert_eq!(h.text("preset"), "Freefall");
        let saved = h.save_state();
        let mut other = harness();
        assert!(other.load_state(&saved));
        assert_eq!(other.param("intensity"), 73.5);
        assert_eq!(other.param("preset"), 5.0);
        assert_eq!(other.param("output"), -3.0);
        assert_eq!(other.param("mix"), 80.0);
        assert_eq!(other.param("space"), 60.0);
        assert_eq!(other.param("riser"), 40.0);
        assert_eq!(other.param("filter"), 70.0);
        assert_eq!(other.param("lowkeep"), 25.0);
        assert_eq!(other.param("curve"), 2.0);
        assert_eq!(other.param("delaysync"), 2.0);
        assert_eq!(other.param("direction"), 1.0);
        assert_eq!(other.text("curve"), "Late");
        assert_eq!(other.text("direction"), "Fall");
    }

    fn rss_kb() -> i64 {
        let status = std::fs::read_to_string("/proc/self/status").unwrap_or_default();
        for line in status.lines() {
            if let Some(rest) = line.strip_prefix("VmRSS:") {
                return rest.trim().trim_end_matches("kB").trim().parse().unwrap_or(-1);
            }
        }
        -1
    }

    #[test]
    fn no_memory_growth_over_lifecycle_and_long_run() {
        // 200x create/process/drop (exercises eg_create/eg_destroy pairing)
        let mut rss_warm = -1i64;
        for i in 0..200 {
            let mut h = harness();
            h.set_param("intensity", 80.0);
            h.set_param("preset", (i % 7) as f64);
            h.set_param("freeze", if i % 3 == 0 { 1.0 } else { 0.0 });
            h.set_param("direction", (i % 2) as f64);
            let (mut l, mut r) = (sine(220.0, 0.4, 48_000), sine(220.0, 0.4, 48_000));
            run(&mut h, &mut l, &mut r);
            drop(h);
            if i == 20 {
                rss_warm = rss_kb();
            }
        }
        let rss_after_cycles = rss_kb();
        assert!(
            rss_after_cycles - rss_warm < 8192,
            "RSS grew {} kB over 180 create/drop cycles",
            rss_after_cycles - rss_warm
        );

        // ~3 minutes of audio with parameter churn on one instance
        let mut h = harness();
        let mut rss_min1 = -1i64;
        for minute in 0..3 {
            for block in 0..45 {
                if block % 5 == 0 {
                    h.set_param("intensity", ((block * 7 + minute * 13) % 111) as f64);
                    h.set_param("preset", ((block + minute) % 7) as f64);
                    h.set_param("space", ((block * 11) % 101) as f64);
                    h.set_param("riser", ((block * 17) % 101) as f64);
                    h.set_param("freeze", if block % 15 == 0 { 1.0 } else { 0.0 });
                    h.set_param("direction", ((block / 10) % 2) as f64);
                }
                let (mut l, mut r) = (sine(330.0, 0.4, 48_000), sine(330.0, 0.4, 48_000));
                run(&mut h, &mut l, &mut r);
            }
            if minute == 0 {
                rss_min1 = rss_kb();
            }
        }
        let rss_end = rss_kb();
        assert!(
            rss_end - rss_min1 < 4096,
            "RSS grew {} kB over long churn run",
            rss_end - rss_min1
        );
    }

    #[test]
    fn mono_bus_does_not_crash() {
        let mut h = harness();
        h.set_param("intensity", 80.0);
        let mut mono = sine(440.0, 0.5, 4096);
        assert!(h.process(&mut [&mut mono]));
        assert!(mono.iter().all(|x| x.is_finite()));
    }
}
