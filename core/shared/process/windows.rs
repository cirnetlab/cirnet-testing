//! Job ownership must be installed before Git or its launcher runs.

use super::*;
use std::mem::{offset_of, size_of};
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle, RawHandle};
use std::os::windows::process::CommandExt;
use std::ptr::{null, null_mut};

const CREATE_SUSPENDED: u32 = 4;
const TH32CS_SNAPTHREAD: u32 = 4;
const THREAD_SUSPEND_RESUME: u32 = 0x0002;
const THREAD_QUERY_LIMITED_INFORMATION: u32 = 0x0800;
const ERROR_NO_MORE_FILES: i32 = 18;
const JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE: u32 = 0x0000_2000;
const JOB_OBJECT_BASIC_ACCOUNTING_INFORMATION: i32 = 1;
const JOB_OBJECT_EXTENDED_LIMIT_INFORMATION: i32 = 9;

#[repr(C)]
#[derive(Default)]
struct ThreadEntry {
    size: u32,
    usage: u32,
    id: u32,
    process_id: u32,
    base_priority: i32,
    delta_priority: i32,
    flags: u32,
}

#[repr(C)]
#[derive(Default)]
struct BasicLimit {
    per_process_user_time: i64,
    per_job_user_time: i64,
    flags: u32,
    minimum_working_set_size: usize,
    maximum_working_set_size: usize,
    active_process_limit: u32,
    affinity: usize,
    priority_class: u32,
    scheduling_class: u32,
}

#[repr(C)]
#[derive(Default)]
struct ExtendedLimit {
    basic: BasicLimit,
    io_counters: [u64; 6],
    process_memory_limit: usize,
    job_memory_limit: usize,
    peak_process_memory_used: usize,
    peak_job_memory_used: usize,
}

#[repr(C)]
#[derive(Default)]
struct Accounting {
    total_user_time: i64,
    total_kernel_time: i64,
    this_period_user_time: i64,
    this_period_kernel_time: i64,
    total_page_faults: u32,
    total_processes: u32,
    active_processes: u32,
    total_terminated_processes: u32,
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn CreateJobObjectW(attributes: *const (), name: *const u16) -> RawHandle;
    fn SetInformationJobObject(job: RawHandle, class: i32, info: *const (), len: u32) -> i32;
    fn AssignProcessToJobObject(job: RawHandle, process: RawHandle) -> i32;
    fn TerminateJobObject(job: RawHandle, exit_code: u32) -> i32;
    fn QueryInformationJobObject(
        job: RawHandle,
        class: i32,
        info: *mut (),
        len: u32,
        returned: *mut u32,
    ) -> i32;
    fn CreateToolhelp32Snapshot(flags: u32, process_id: u32) -> RawHandle;
    fn Thread32First(snapshot: RawHandle, entry: *mut ThreadEntry) -> i32;
    fn Thread32Next(snapshot: RawHandle, entry: *mut ThreadEntry) -> i32;
    fn OpenThread(access: u32, inherit: i32, id: u32) -> RawHandle;
    fn GetProcessIdOfThread(thread: RawHandle) -> u32;
    fn ResumeThread(thread: RawHandle) -> u32;
}

pub(super) struct Group(OwnedHandle);

pub(super) fn start(command: &mut Command) -> Result<OwnedProcess, Failure> {
    let group = Group::new().map_err(Failure::Containment)?;
    let mut child = command
        .creation_flags(CREATE_SUSPENDED)
        .spawn()
        .map_err(Failure::Start)?;
    // SAFETY: The handles stay live, and the suspended primary thread cannot run before assignment.
    let assigned =
        unsafe { AssignProcessToJobObject(group.0.as_raw_handle(), child.as_raw_handle()) };
    if let Err(error) = check(assigned) {
        let reason = Failure::Containment(error);
        let _ = child.kill();
        let deadline = Instant::now() + CLEANUP_LIMIT;
        while Instant::now() < deadline {
            if let Ok(Some(_)) = child.try_wait() {
                return Err(reason);
            }
            snooze(deadline);
        }
        return Err(Failure::Cleanup(Box::new(reason)));
    }
    let mut owned = OwnedProcess {
        child,
        group,
        finished: false,
    };
    if let Err(error) = resume_primary_thread(owned.child.id()) {
        return owned.stop(Failure::Containment(error), None);
    }
    Ok(owned)
}

impl Group {
    fn new() -> io::Result<Self> {
        // SAFETY: Null attributes and name create an unnamed non-inheritable job.
        let handle = unsafe { CreateJobObjectW(null(), null()) };
        let job = own(handle)?;
        let limit = ExtendedLimit {
            basic: BasicLimit {
                flags: JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE,
                ..Default::default()
            },
            ..Default::default()
        };
        // SAFETY: The C-layout buffer and size match the declared job information class.
        check(unsafe {
            SetInformationJobObject(
                job.as_raw_handle(),
                JOB_OBJECT_EXTENDED_LIMIT_INFORMATION,
                (&limit as *const ExtendedLimit).cast(),
                size_of::<ExtendedLimit>() as u32,
            )
        })?;
        Ok(Self(job))
    }

    pub(super) fn has_members(&self) -> io::Result<bool> {
        let mut account = Accounting::default();
        // SAFETY: Windows writes to the C-layout buffer with the supplied size.
        check(unsafe {
            QueryInformationJobObject(
                self.0.as_raw_handle(),
                JOB_OBJECT_BASIC_ACCOUNTING_INFORMATION,
                (&mut account as *mut Accounting).cast(),
                size_of::<Accounting>() as u32,
                null_mut(),
            )
        })?;
        Ok(account.active_processes != 0)
    }

    pub(super) fn terminate(&self) -> io::Result<()> {
        // SAFETY: The handle references only this operation's owned Git job.
        check(unsafe { TerminateJobObject(self.0.as_raw_handle(), 1) })
    }

    pub(super) fn stopped_after_signal(&self) -> bool {
        matches!(self.has_members(), Ok(false))
    }
}

fn resume_primary_thread(process_id: u32) -> io::Result<()> {
    // The standard library retains a process handle only. With CREATE_SUSPENDED,
    // the target has a single primary thread and thread enumeration does not start it.
    // SAFETY: This call takes a system thread snapshot and dereferences no Rust data.
    let snapshot = own(unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0) })?;
    let mut entry = ThreadEntry {
        size: size_of::<ThreadEntry>() as u32,
        ..ThreadEntry::default()
    };
    // SAFETY: The structure uses the Win32 THREADENTRY32 field order and widths.
    check(unsafe { Thread32First(snapshot.as_raw_handle(), &mut entry) })?;
    loop {
        let owner_end = offset_of!(ThreadEntry, process_id) + size_of::<u32>();
        if entry.size as usize >= owner_end && entry.process_id == process_id {
            // SAFETY: Access is limited to verifying and resuming the identified thread.
            let thread = own(unsafe {
                OpenThread(
                    THREAD_SUSPEND_RESUME | THREAD_QUERY_LIMITED_INFORMATION,
                    0,
                    entry.id,
                )
            })?;
            // SAFETY: The handle remains owned while its current process ID is checked.
            let owner = unsafe { GetProcessIdOfThread(thread.as_raw_handle()) };
            if owner != process_id {
                return Err(io::Error::other("Git primary thread ownership changed"));
            }
            // SAFETY: Git is already in its job and the thread handle stays live.
            return match unsafe { ResumeThread(thread.as_raw_handle()) } {
                1 => Ok(()),
                u32::MAX => Err(io::Error::last_os_error()),
                _ => Err(io::Error::other(
                    "unexpected Git primary thread suspend count",
                )),
            };
        }
        entry.size = size_of::<ThreadEntry>() as u32;
        // SAFETY: The live snapshot and writable entry are valid across enumeration.
        if let Err(error) = check(unsafe { Thread32Next(snapshot.as_raw_handle(), &mut entry) }) {
            if error.raw_os_error() == Some(ERROR_NO_MORE_FILES) {
                return Err(io::Error::other(
                    "cannot find the suspended Git primary thread",
                ));
            }
            return Err(error);
        }
    }
}

fn own(handle: RawHandle) -> io::Result<OwnedHandle> {
    if handle.is_null() || handle as isize == -1 {
        return Err(io::Error::last_os_error());
    }
    // SAFETY: Each caller transfers the sole newly opened, valid kernel handle.
    Ok(unsafe { OwnedHandle::from_raw_handle(handle) })
}

fn check(result: i32) -> io::Result<()> {
    if result == 0 {
        Err(io::Error::last_os_error())
    } else {
        Ok(())
    }
}
