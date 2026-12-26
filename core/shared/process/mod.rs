//! Bounded subprocess I/O for local Git commands only.

use std::fmt;
use std::io::{self, Read};
use std::process::{Child, ChildStdin, ChildStdout, Command, ExitStatus, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

const POLL: Duration = Duration::from_millis(5);
const CLEANUP_LIMIT: Duration = Duration::from_secs(1);

#[derive(Debug)]
pub(super) enum Failure {
    Cancelled,
    TimedOut,
    Start(io::Error),
    Containment(io::Error),
    Exit(ExitStatus),
    InvalidOutput(String),
    OutputLimit,
    Cleanup(Box<Failure>),
}

impl From<String> for Failure {
    fn from(error: String) -> Self {
        Self::InvalidOutput(error)
    }
}

impl fmt::Display for Failure {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Cancelled => formatter.write_str("Git snapshot read cancelled"),
            Self::TimedOut => formatter.write_str("Git snapshot read timed out"),
            Self::Start(error) => write!(formatter, "cannot start Git subprocess: {error}"),
            Self::Containment(error) => write!(formatter, "cannot contain Git subprocess: {error}"),
            Self::Exit(status) => write!(formatter, "Git subprocess failed ({status})"),
            Self::InvalidOutput(error) => {
                write!(formatter, "invalid Git subprocess output: {error}")
            }
            Self::OutputLimit => {
                formatter.write_str("Git subprocess output exceeds the size limit")
            }
            Self::Cleanup(error) => {
                write!(formatter, "{error}. Git subprocess cleanup unconfirmed")
            }
        }
    }
}

pub(super) struct Control<'a> {
    deadline: Instant,
    cancel: &'a AtomicBool,
}

impl<'a> Control<'a> {
    pub(super) fn new(timeout: Duration, cancel: &'a AtomicBool) -> Self {
        Self {
            deadline: Instant::now() + timeout,
            cancel,
        }
    }

    pub(super) fn check(&self) -> Result<(), Failure> {
        if self.cancel.load(Ordering::Acquire) {
            return Err(Failure::Cancelled);
        }
        if Instant::now() >= self.deadline {
            return Err(Failure::TimedOut);
        }
        Ok(())
    }

    pub(super) fn run<T: Send + 'static>(
        &self,
        command: &mut Command,
        has_input: bool,
        io: impl FnOnce(Option<ChildStdin>, ChildStdout) -> Result<T, Failure> + Send + 'static,
    ) -> Result<T, Failure> {
        self.check()?;
        command
            .stdin(if has_input {
                Stdio::piped()
            } else {
                Stdio::null()
            })
            .stdout(Stdio::piped())
            .stderr(Stdio::null());
        let mut owned = platform::start(command)?;
        let mut worker = None;
        let result = (|| {
            let stdout = owned
                .child
                .stdout
                .take()
                .ok_or_else(|| Failure::InvalidOutput("missing Git output stream".into()))?;
            let stdin = owned.child.stdin.take();
            worker = Some(
                thread::Builder::new()
                    .name("git-snapshot-io".to_owned())
                    .spawn(move || io(stdin, stdout))
                    .map_err(Failure::Start)?,
            );
            self.wait_for_io(&mut worker, &mut owned.child)
        })();

        match result {
            Ok((value, status)) => {
                let descendants = owned.group.has_members().map_err(Failure::Containment);
                match descendants {
                    Ok(false) => {
                        owned.finished = true;
                        self.check()?;
                        if status.success() {
                            Ok(value)
                        } else {
                            Err(Failure::Exit(status))
                        }
                    }
                    Ok(true) => owned.stop(
                        Failure::Containment(io::Error::other("a process outlived Git")),
                        worker,
                    ),
                    Err(error) => owned.stop(error, worker),
                }
            }
            Err(error) => owned.stop(error, worker),
        }
    }

    fn wait_for_io<T>(
        &self,
        worker: &mut Option<JoinHandle<Result<T, Failure>>>,
        child: &mut Child,
    ) -> Result<(T, ExitStatus), Failure> {
        // Keep the child unreaped while its pipes are pending so Linux cannot recycle
        // the process-group ID before timeout or cancellation sends its signal.
        while worker.as_ref().is_some_and(|worker| !worker.is_finished()) {
            self.check()?;
            snooze(self.deadline);
        }
        self.check()?;
        let value = worker
            .take()
            .expect("Git I/O worker started before waiting")
            .join()
            .map_err(|_| Failure::InvalidOutput("Git I/O worker failed".into()))??;
        loop {
            self.check()?;
            if let Some(status) = child.try_wait().map_err(Failure::Containment)? {
                return Ok((value, status));
            }
            snooze(self.deadline);
        }
    }
}

pub(super) fn capture(stdout: impl Read, limit: usize) -> Result<Vec<u8>, Failure> {
    let mut output = Vec::new();
    stdout
        .take(limit as u64 + 1)
        .read_to_end(&mut output)
        .map_err(|error| Failure::InvalidOutput(error.to_string()))?;
    if output.len() > limit {
        return Err(Failure::OutputLimit);
    }
    Ok(output)
}

struct OwnedProcess {
    child: Child,
    group: platform::Group,
    finished: bool,
}

impl OwnedProcess {
    fn stop<T>(
        &mut self,
        reason: Failure,
        worker: Option<JoinHandle<Result<T, Failure>>>,
    ) -> Result<T, Failure> {
        let signalled = self.group.terminate().is_ok();
        if !signalled {
            let _ = self.child.kill();
        }
        let deadline = Instant::now() + CLEANUP_LIMIT;
        loop {
            if let Ok(Some(_)) = self.child.try_wait() {
                if worker.as_ref().is_none_or(JoinHandle::is_finished)
                    && (!signalled || self.group.stopped_after_signal())
                {
                    if let Some(worker) = worker {
                        let _ = worker.join();
                    }
                    self.finished = signalled;
                    if signalled {
                        return Err(reason);
                    }
                    break;
                }
            }
            if Instant::now() >= deadline {
                break;
            }
            snooze(deadline);
        }
        Err(Failure::Cleanup(Box::new(reason)))
    }
}

impl Drop for OwnedProcess {
    fn drop(&mut self) {
        if !self.finished && self.group.terminate().is_err() {
            let _ = self.child.kill();
        }
    }
}

fn snooze(deadline: Instant) {
    thread::sleep(POLL.min(deadline.saturating_duration_since(Instant::now())));
}

#[cfg(unix)]
mod platform {
    use super::*;
    use std::os::unix::process::CommandExt;

    pub(super) struct Group(i32);

    pub(super) fn start(command: &mut Command) -> Result<OwnedProcess, Failure> {
        let child = command.process_group(0).spawn().map_err(Failure::Start)?;
        Ok(OwnedProcess {
            group: Group(child.id() as i32),
            child,
            finished: false,
        })
    }

    impl Group {
        pub(super) fn has_members(&self) -> io::Result<bool> {
            self.signal(0)
        }

        pub(super) fn terminate(&self) -> io::Result<()> {
            self.signal(9).map(|_| ())
        }

        pub(super) fn stopped_after_signal(&self) -> bool {
            // A successful group SIGKILL cannot be handled by its members. The
            // host may retain orphaned zombie entries until their reaper runs.
            true
        }

        fn signal(&self, signal: i32) -> io::Result<bool> {
            unsafe extern "C" {
                fn kill(pid: i32, signal: i32) -> i32;
            }

            // SAFETY: A negative process-group ID targets the group made by process_group(0).
            if unsafe { kill(-self.0, signal) } == 0 {
                return Ok(true);
            }
            let error = io::Error::last_os_error();
            if error.raw_os_error() == Some(3) {
                // ESRCH on the supported Unix hosts.
                return Ok(false);
            }
            Err(error)
        }
    }
}

#[cfg(windows)]
mod windows;
#[cfg(windows)]
use windows as platform;

#[cfg(not(any(windows, unix)))]
mod platform {
    use super::*;

    pub(super) struct Group;

    pub(super) fn start(_: &mut Command) -> Result<OwnedProcess, Failure> {
        Err(Failure::Containment(io::Error::new(
            io::ErrorKind::Unsupported,
            "no Git process containment for this platform",
        )))
    }

    impl Group {
        pub(super) fn has_members(&self) -> io::Result<bool> {
            Ok(false)
        }

        pub(super) fn terminate(&self) -> io::Result<()> {
            Ok(())
        }

        pub(super) fn stopped_after_signal(&self) -> bool {
            true
        }
    }
}
