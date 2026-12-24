//! Adapter between fmdb and the Ultimate_Model engine `vendor/engines/dryhb-26.3` (Minecraft Java 26.3).
//!
//! This file is specific to that one engine. The engine's own files are an unchanged copy; everything fmdb needs to bridge
//! the two lives here and in `vendor/engines/dryhb-26.3/adapter/adapter.c`.
//!
//! # How it is linked
//! `build.rs` compiles `vendor/engines/dryhb-26.3/adapter/adapter.c` into the fmdb binary using clang-cl on MSVC or GCC/Clang
//! elsewhere. That file includes the engine's `drv_cases.c`
//! (reusing its block-line parser) and runs the engine's outcome loop, recording what fmdb needs and the engine's own
//! `umcases --classify` does not print: the tick where the repeating cycle starts and how far the machine moved. It exposes one
//! C function, `fmdb_mc263_trial`, declared below.
//!
//! # Pipeline (`trial`)
//! 1. [`block_line`] turns each fmdb [`Block`] (1.13+ names and properties) into an engine start line,
//!    `x y z name key=value ...` (booleans are `0`/`1`, a piston is `piston sticky=0|1`).
//! 2. The activated piston gets a block update, an observer gets an observer tick in 2 gt. This is the natural activation.
//! 3. `fmdb_mc263_trial` places the world, applies the trigger, runs one tick and then steps until the state repeats
//!    (snapshots equal up to translation, including block-entity progress and pending ticks), the machine stops, or the tick
//!    budget ends.
//! 4. The outcome code becomes a [`Trial`]:
//!    - 250 (flying): status 1, `start` = tick of the earlier snapshot, `period` = ticks between the two snapshots, `shift` =
//!      translation of the lowest corner between them. As upstream requires, some tick of the cycle must hold the machine's
//!      original material (the adapter's `mc263_body`); a machine that loses or gains blocks is an error instead.
//!    - 251 (repeats in place): status 0 with the same cycle fields and a zero shift.
//!    - 0..240 (nothing left pending): status 0, `start` = the tick it died, `period` 1.
//!    - 252 (undecided at the budget), 253 (out of scope) and 254 (box or capacity overflow) are errors.
//!
//! Ticks count from the trigger tick as 1, so they are not the same numbers as `simulation` or `mc112_core_tnt` report.
//! `minimal_push_limit` is the most blocks one piston move carried during the run (the adapter counts them, see
//! `mc263_tick`). `pinhole_size` is left 0 here; `Engine::trial` fills it from the shift for every engine.
//!
//! # Input mapping
//! - Normalized `cobblestone` becomes the engine's one inert solid (`sandstone`); normalized orange glazed terracotta
//!   becomes its push-only `cyan_glazed_terracotta`.
//! - `note_block` uses its `instrument` (harp, basedrum, hat, bass or snare only; another instrument is an error) and `note`.
//! - Blocks the engine has no mapping for (bedrock, barrier, ...) are an error, never silently replaced. This also protects
//!   the engine: its parser calls `exit()` on a missing key or unknown name, so every key is always supplied here.
//!
//! # Limits
//! - The engine world is a fixed grid that does not scroll. A machine that reaches the edge stops with 254.
//! - Parallel trials use isolated, reusable helper processes. Single-worker calls use the linked engine under a mutex.
//! - Pulse activation (the upstream starting power pulse) is for pistons only: the adapter makes the piston extend as if
//!   powered with the engine's own extend step, then checks it on real power alone after one tick.
//! - Supported schematic entities are placed through the upstream driver; native snapshots include their runtime state.
//! - Random values are fixed by the engine (all 0), and explosions stop the run with 253.
//!
//! Compare with the upstream simulator and the 1.12 engine: `cargo run --example engines_probe -- <schematic> [maxTicks]`.
use crate::simulation::Trial;
use anyhow::{bail, ensure, Context, Result};
use fmdb_core::{Block, Pos};
use std::fmt::Write as _;

fn prop<'a>(b: &'a Block, k: &str, default: &'a str) -> &'a str {
    b.properties.get(k).map(String::as_str).unwrap_or(default)
}
fn flag(b: &Block, k: &str) -> u8 {
    u8::from(prop(b, k, "false") == "true")
}

/// fmdb block -> `<engine block name> [key=value ...]`.
pub fn block_line(b: &Block) -> Result<String> {
    let facing = prop(b, "facing", "north");
    let name = b.name.strip_prefix("minecraft:").unwrap_or(&b.name);
    Ok(match name {
        "cobblestone" | "stone" | "sandstone" => "sandstone".into(),
        "glass" => "glass".into(),
        "cobblestone_wall" => super::wall_line(b, super::Engine::Mc263CoreTnt)?,
        "slime_block" | "honey_block" | "redstone_block" | "obsidian" => name.into(),
        "tnt" => {
            ensure!(
                prop(b, "unstable", "false") != "true",
                "unstable TNT is not supported"
            );
            "tnt".into()
        }
        "sand" => "sand".into(),
        "anvil" | "chipped_anvil" | "damaged_anvil" => format!("anvil facing={facing}"),
        "orange_glazed_terracotta" | "cyan_glazed_terracotta" => {
            format!("cyan_glazed_terracotta facing={facing}")
        }
        "observer" => format!("observer facing={facing} powered={}", flag(b, "powered")),
        "piston" | "sticky_piston" => format!(
            "piston sticky={} facing={facing} extended={}",
            u8::from(name == "sticky_piston"),
            flag(b, "extended")
        ),
        "piston_head" => format!(
            "piston_head sticky={} facing={facing} short={}",
            u8::from(prop(b, "type", "normal") == "sticky"),
            flag(b, "short")
        ),
        "note_block" => {
            let instrument = prop(b, "instrument", "harp");
            ensure!(
                ["harp", "basedrum", "hat", "bass", "snare"].contains(&instrument),
                "MC26.3/Core_tnt note blocks support only harp, basedrum, hat, bass and snare, not {instrument}"
            );
            format!(
                "note_block instrument={instrument} note={} powered={}",
                prop(b, "note", "0"),
                flag(b, "powered")
            )
        }
        "redstone_lamp" => format!("redstone_lamp lit={}", flag(b, "lit")),
        "iron_trapdoor" => format!(
            "iron_trapdoor facing={facing} half={} open={} powered={}",
            prop(b, "half", "bottom"),
            flag(b, "open"),
            flag(b, "powered")
        ),
        "oak_fence_gate" => format!(
            "oak_fence_gate facing={facing} open={} powered={} in_wall={}",
            flag(b, "open"),
            flag(b, "powered"),
            flag(b, "in_wall")
        ),
        "rail" => format!("rail shape={}", prop(b, "shape", "north_south")),
        "powered_rail" | "detector_rail" | "activator_rail" => {
            format!(
                "{name} shape={} powered={}",
                prop(b, "shape", "north_south"),
                flag(b, "powered")
            )
        }
        _ => bail!("no MC26.3/Core_tnt engine mapping for {}", b.name),
    })
}

/// Run the engine and turn its outcome into a fmdb `Trial`. Observers are fired, everything else gets a block update.
pub fn trial(
    blocks: &[Block],
    entities: &[nucleation::Entity],
    trigger: Pos,
    max_ticks: u32,
    pulse: bool,
) -> Result<Trial> {
    ensure!(
        (1..=1_000_000).contains(&max_ticks),
        "tick budget must be between 1 and 1000000"
    );
    let trigger_block = blocks
        .iter()
        .find(|b| b.pos == trigger)
        .context("trigger is not a machine block")?;
    let observer = trigger_block.name.ends_with("observer");
    ensure!(
        !(pulse && observer),
        "the starting power pulse applies to pistons only"
    );
    let kind = if pulse { 2 } else { i32::from(observer) };
    let mut start = String::new();
    for b in blocks {
        writeln!(
            start,
            "{} {} {} {}",
            b.pos.x,
            b.pos.y,
            b.pos.z,
            block_line(b)?
        )?;
    }
    for entity in entities {
        writeln!(
            start,
            "{}",
            crate::entities::line(entity, crate::engine::Engine::Mc263CoreTnt, 0)?
        )?;
    }
    native::run(start, kind, trigger, max_ticks)
}

pub(super) fn trial_events(
    blocks: &[Block],
    entities: &[nucleation::Entity],
    events: &[crate::starting_sequence::Event],
    max_ticks: u32,
) -> Result<Trial> {
    let mut start = String::new();
    for b in blocks {
        writeln!(
            start,
            "{} {} {} {}",
            b.pos.x,
            b.pos.y,
            b.pos.z,
            block_line(b)?
        )?;
    }
    for entity in entities {
        writeln!(
            start,
            "{}",
            crate::entities::line(entity, crate::engine::Engine::Mc263CoreTnt, 0)?
        )?;
    }
    for event in events {
        writeln!(
            start,
            "fmdb_start {} {} {} {} {}",
            event.tick, event.kind, event.x, event.y, event.z
        )?;
    }
    native::run(
        start,
        3,
        blocks.first().context("empty world")?.pos,
        max_ticks,
    )
}

/// The compiled engine (see `build.rs`).
pub(crate) struct Session {
    _workers: Option<std::sync::Arc<native::WorkerPool>>,
}

pub(crate) fn session() -> Result<Session> {
    Ok(Session {
        _workers: if rayon::current_num_threads() > 1 {
            Some(native::workers()?)
        } else {
            None
        },
    })
}

mod native {
    use super::*;
    use std::ffi::{c_char, CStr, CString};
    use std::{
        io::{BufRead, BufReader, BufWriter, Write},
        process::{Child, ChildStdin, ChildStdout, Command, Stdio},
        sync::{Arc, Mutex, Weak},
    };

    #[repr(C)]
    struct NativeTrial {
        code: i32,
        gt: i32,
        start: i32,
        x: i32,
        y: i32,
        z: i32,
        complete: i32,
        push: i32,
        error: [c_char; 256],
    }
    extern "C" {
        fn fmdb_mc263_trial(
            start_lines: *const c_char,
            kind: i32,
            tx: i32,
            ty: i32,
            tz: i32,
            max_ticks: u32,
            result: *mut NativeTrial,
        );
    }

    /// The engine keeps its world in global state.
    static ENGINE: Mutex<()> = Mutex::new(());

    struct Worker {
        child: Child,
        input: BufWriter<ChildStdin>,
        output: BufReader<ChildStdout>,
    }

    impl Drop for Worker {
        fn drop(&mut self) {
            let _ = self.child.kill();
            let _ = self.child.wait();
        }
    }

    impl Worker {
        fn spawn(program: &std::path::Path) -> Result<Self> {
            let mut command = Command::new(program);
            command
                .stdin(Stdio::piped())
                .stdout(Stdio::piped())
                .stderr(Stdio::null());
            #[cfg(windows)]
            {
                use std::os::windows::process::CommandExt;
                command.creation_flags(0x08000000); // CREATE_NO_WINDOW
            }
            let mut child = {
                let mut attempts = 0;
                loop {
                    match command.spawn() {
                        Ok(child) => break child,
                        Err(error)
                            if error.raw_os_error() == Some(26) && attempts < 10 =>
                        {
                            attempts += 1;
                            std::thread::sleep(std::time::Duration::from_millis(10));
                        }
                        Err(error) => return Err(error).context("start Dryhb 26.3 worker"),
                    }
                }
            };
            let input = BufWriter::new(child.stdin.take().context("worker stdin")?);
            let output = BufReader::new(child.stdout.take().context("worker stdout")?);
            Ok(Self {
                child,
                input,
                output,
            })
        }

        fn run(
            &mut self,
            start: &str,
            kind: i32,
            trigger: Pos,
            max_ticks: u32,
        ) -> Result<NativeTrial> {
            writeln!(
                self.input,
                "{kind} {} {} {} {max_ticks} {}",
                trigger.x,
                trigger.y,
                trigger.z,
                start.len()
            )?;
            self.input.write_all(start.as_bytes())?;
            self.input.flush()?;
            let mut header = String::new();
            ensure!(
                self.output.read_line(&mut header)? > 0,
                "Dryhb 26.3 worker exited without a result"
            );
            let values = header
                .split_whitespace()
                .map(str::parse::<i32>)
                .collect::<std::result::Result<Vec<_>, _>>()?;
            ensure!(values.len() == 8, "invalid Dryhb 26.3 worker response");
            let mut message = String::new();
            ensure!(
                self.output.read_line(&mut message)? > 0,
                "missing worker diagnostic"
            );
            let mut error = [0; 256];
            for (target, byte) in error.iter_mut().take(255).zip(message.trim_end().bytes()) {
                *target = byte as c_char;
            }
            Ok(NativeTrial {
                code: values[0],
                gt: values[1],
                start: values[2],
                x: values[3],
                y: values[4],
                z: values[5],
                complete: values[6],
                push: values[7],
                error,
            })
        }
    }

    /// Workers are dropped before the embedded program's private directory.
    pub(super) struct WorkerPool {
        idle: Mutex<Vec<Worker>>,
        directory: tempfile::TempDir,
    }

    impl WorkerPool {
        fn new() -> Result<Self> {
            let directory = tempfile::tempdir()?;
            let program = directory
                .path()
                .join(if cfg!(windows) { "mc263.exe" } else { "mc263" });
            std::fs::write(&program, include_bytes!(env!("FMDB_UMCASES_MC263")))?;
            #[cfg(unix)]
            {
                use std::os::unix::fs::PermissionsExt;
                std::fs::set_permissions(&program, std::fs::Permissions::from_mode(0o700))?;
            }
            Ok(Self {
                idle: Mutex::new(Vec::new()),
                directory,
            })
        }

        fn run(&self, start: &str, kind: i32, trigger: Pos, max_ticks: u32) -> Result<NativeTrial> {
            let worker = self
                .idle
                .lock()
                .unwrap_or_else(|error| error.into_inner())
                .pop();
            let mut worker = match worker {
                Some(worker) => worker,
                None => Worker::spawn(&self.directory.path().join(if cfg!(windows) {
                    "mc263.exe"
                } else {
                    "mc263"
                }))?,
            };
            let result = worker.run(start, kind, trigger, max_ticks)?;
            self.idle
                .lock()
                .unwrap_or_else(|error| error.into_inner())
                .push(worker);
            Ok(result)
        }
    }

    pub(super) fn workers() -> Result<Arc<WorkerPool>> {
        static WORKERS: Mutex<Weak<WorkerPool>> = Mutex::new(Weak::new());
        let mut slot = WORKERS.lock().unwrap_or_else(|error| error.into_inner());
        if let Some(pool) = slot.upgrade() {
            return Ok(pool);
        }
        let pool = Arc::new(WorkerPool::new().map_err(|error| {
            crate::engine::Unavailable(format!("unpack bundled Dryhb 26.3 worker: {error:#}"))
        })?);
        *slot = Arc::downgrade(&pool);
        Ok(pool)
    }

    pub fn run(start: String, kind: i32, trigger: Pos, max_ticks: u32) -> Result<Trial> {
        let mut out = NativeTrial {
            code: 0,
            gt: 0,
            start: 0,
            x: 0,
            y: 0,
            z: 0,
            complete: 0,
            push: 0,
            error: [0; 256],
        };
        if rayon::current_thread_index().is_some() && rayon::current_num_threads() > 1 {
            out = workers()?
                .run(&start, kind, trigger, max_ticks)
                .map_err(|error| {
                    crate::engine::Unavailable(format!("Dryhb 26.3 worker failed: {error:#}"))
                })?;
        } else {
            let start = CString::new(start)?;
            let _guard = ENGINE.lock().unwrap_or_else(|e| e.into_inner());
            unsafe {
                fmdb_mc263_trial(
                    start.as_ptr(),
                    kind,
                    trigger.x,
                    trigger.y,
                    trigger.z,
                    max_ticks,
                    &mut out,
                )
            };
        }
        decode(out, max_ticks)
    }

    fn decode(out: NativeTrial, max_ticks: u32) -> Result<Trial> {
        let shift = Pos::new(out.x, out.y, out.z);
        match out.code {
            250 if out.complete == 0 => {
                bail!("the repeating cycle never holds the original machine (changed shape)")
            }
            250 | 251 => Ok(Trial {
                status: i32::from(out.code == 250),
                ticks: out.gt as u32,
                start: out.start as u32,
                period: (out.gt - out.start) as u32,
                shift,
                pinhole_size: 0,
                minimal_push_limit: out.push as u32,
            }),
            0..=240 => Ok(Trial {
                status: 0,
                ticks: out.gt as u32,
                start: out.gt as u32,
                period: 1,
                shift: Pos::new(0, 0, 0),
                pinhole_size: 0,
                minimal_push_limit: out.push as u32,
            }),
            252 => bail!("tick budget exhausted after {max_ticks} ticks without a repeated state"),
            code => {
                let message = unsafe { CStr::from_ptr(out.error.as_ptr()) }.to_string_lossy();
                bail!("engine outcome {code}: {message}")
            }
        }
    }

    #[cfg(test)]
    mod tests {
        use super::*;

        #[test]
        fn worker_reuses_its_process_resets_state_and_cleans_up() -> Result<()> {
            let pool = WorkerPool::new()?;
            let directory = pool.directory.path().to_owned();
            let trigger = Pos::new(0, 100, 0);
            let mut process_id = None;
            for (i, (start, kind)) in [
                ("0 100 0 piston sticky=0 facing=east extended=0\n", 0),
                ("0 100 0 observer facing=east powered=0\n", 1),
                ("0 100 0 piston sticky=0 facing=east extended=0\n", 0),
            ]
            .into_iter()
            .enumerate()
            {
                let expected = run(start.into(), kind, trigger, 64)?;
                let actual = decode(pool.run(start, kind, trigger, 64)?, 64)?;
                assert_eq!(actual, expected);
                let workers = pool.idle.lock().unwrap();
                assert_eq!(workers.len(), 1);
                let current_id = workers[0].child.id();
                if let Some(expected) = process_id {
                    assert_eq!(current_id, expected, "request {i}");
                }
                process_id = Some(current_id);
            }
            drop(pool);
            assert!(!directory.exists());
            Ok(())
        }
    }
}
