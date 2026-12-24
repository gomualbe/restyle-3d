//! A tool of ours running beside the menu: its lines, its exit, and stopping it with everything it started.

use std::ffi::OsString;
use std::io::{BufRead, BufReader, Read};
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::time::{Duration, Instant};

pub struct Running {
    child: Child,
    /// Closing it asks the setup tool to stop by itself.
    stdin: Option<ChildStdin>,
    lines: Receiver<String>,
    /// Killed past this, once asked to stop.
    until: Option<Instant>,
    group: Group,
}

/// Opens a file or folder with the program the system has for it.
pub fn open(path: &std::path::Path) -> std::io::Result<()> {
    let with = if cfg!(windows) {
        "explorer"
    } else if cfg!(target_os = "macos") {
        "open"
    } else {
        "xdg-open"
    };
    let mut opener = Command::new(with).arg(path).spawn()?;
    // waited for, so it leaves nothing behind
    std::thread::spawn(move || opener.wait());
    Ok(())
}

fn read(from: impl Read + Send + 'static, to: Sender<String>) {
    std::thread::spawn(move || {
        let mut from = BufReader::new(from);
        let mut line = Vec::new();
        while matches!(from.read_until(b'\n', &mut line), Ok(count) if count > 0) {
            if to.send(String::from_utf8_lossy(&line).trim_end().to_owned()).is_err() {
                break;
            }
            line.clear();
        }
    });
}

impl Running {
    pub fn start(line: &[OsString], variables: &[(&str, OsString)]) -> std::io::Result<Running> {
        let mut command = Command::new(&line[0]);
        command.args(&line[1..]).envs(variables.iter().map(|(name, value)| (name, value)));
        command.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped());
        Group::prepare(&mut command);
        let mut child = command.spawn()?;
        let group = Group::of(&child);
        let (to, lines) = channel();
        read(child.stdout.take().expect("piped"), to.clone());
        read(child.stderr.take().expect("piped"), to);
        Ok(Running { stdin: child.stdin.take(), child, lines, until: None, group })
    }

    /// The lines written since the last call.
    pub fn lines(&self) -> Vec<String> {
        self.lines.try_iter().collect()
    }

    /// Its exit code, once it's over.
    pub fn over(&mut self) -> Option<i32> {
        if self.until.is_some_and(|until| Instant::now() >= until) {
            self.until = None;
            self.group.kill();
        }
        match self.child.try_wait() {
            Ok(status) => status.map(|status| status.code().unwrap_or(-1)),
            Err(_) => Some(-1),
        }
    }

    /// Asks it to stop, and kills it if it's still there after grace.
    pub fn stop(&mut self, grace: Duration) {
        self.stdin = None;
        self.until = Some(Instant::now() + grace);
    }
}

impl Drop for Running {
    fn drop(&mut self) {
        if !matches!(self.child.try_wait(), Ok(Some(_))) {
            self.group.kill();
            let _ = self.child.wait();
        }
    }
}

/// The child and what it starts, killed together. Windows does it by itself too if we go away.
#[cfg(windows)]
struct Group(windows_sys::Win32::Foundation::HANDLE);

#[cfg(windows)]
impl Group {
    fn prepare(command: &mut Command) {
        use std::os::windows::process::CommandExt;
        const NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(NO_WINDOW);
    }

    fn of(child: &Child) -> Group {
        use std::os::windows::io::AsRawHandle;
        use windows_sys::Win32::System::JobObjects::*;
        // SAFETY: plain calls with a job of our own and the child's live handle; the limits are a zeroed C struct
        unsafe {
            let job = CreateJobObjectW(std::ptr::null(), std::ptr::null());
            let mut limits: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = std::mem::zeroed();
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, (&raw const limits).cast(), size_of_val(&limits) as u32);
            if AssignProcessToJobObject(job, child.as_raw_handle()) == 0 {
                log::warn!("the tool runs outside our job, {}", std::io::Error::last_os_error());
            }
            Group(job)
        }
    }

    fn kill(&self) {
        // SAFETY: the job is open until drop
        unsafe { windows_sys::Win32::System::JobObjects::TerminateJobObject(self.0, 1) };
    }
}

#[cfg(windows)]
impl Drop for Group {
    fn drop(&mut self) {
        // SAFETY: opened in of, closed once
        unsafe { windows_sys::Win32::Foundation::CloseHandle(self.0) };
    }
}

#[cfg(unix)]
struct Group(libc::pid_t);

#[cfg(unix)]
impl Group {
    fn prepare(command: &mut Command) {
        use std::os::unix::process::CommandExt;
        command.process_group(0);
    }

    fn of(child: &Child) -> Group {
        Group(child.id() as libc::pid_t)
    }

    fn kill(&self) {
        // SAFETY: the group the child leads, not waited for yet
        unsafe { libc::killpg(self.0, libc::SIGKILL) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn shell(script: &str) -> Running {
        let line: Vec<OsString> = if cfg!(windows) { ["cmd", "/c", script] } else { ["sh", "-c", script] }.map(Into::into).into();
        Running::start(&line, &[("FABSTYLE_TEST", "caff\u{e8}".into())]).unwrap()
    }

    fn wait(running: &mut Running) -> i32 {
        let start = Instant::now();
        loop {
            if let Some(code) = running.over() {
                return code;
            }
            assert!(start.elapsed() < Duration::from_secs(20), "it never ended");
            std::thread::sleep(Duration::from_millis(20));
        }
    }

    #[test]
    fn lines_and_the_exit_code_come_back() {
        let mut running = shell("echo one&& echo two&& exit 3");
        assert_eq!(wait(&mut running), 3);
        std::thread::sleep(Duration::from_millis(200));
        assert_eq!(running.lines(), ["one", "two"]);
    }

    #[test]
    fn one_that_does_not_stop_is_killed() {
        let mut running = shell(if cfg!(windows) { "ping -n 60 127.0.0.1 >nul" } else { "sleep 60" });
        assert_eq!(running.over(), None);
        let start = Instant::now();
        running.stop(Duration::from_millis(100));
        wait(&mut running);
        assert!(start.elapsed() < Duration::from_secs(10));
    }

    #[test]
    fn a_missing_program_is_an_error() {
        assert!(Running::start(&["fabstyle-no-such-program".into()], &[]).is_err());
    }
}
