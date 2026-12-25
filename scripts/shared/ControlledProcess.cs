using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

namespace Cirnet
{
    public sealed class ControlledProcess : IDisposable
    {
        private const int PollMilliseconds = 15;
        private const int CleanupMilliseconds = 5000;
        private const int StartupMilliseconds = 10000;
        private const int ExitGraceMilliseconds = 150;
        private const int OutputGraceMilliseconds = 2000;
        private readonly CancellationTokenSource cancellation = new CancellationTokenSource();
        private readonly Task<Result> work;

        public enum Outcome
        {
            Finished, TimedOut, DescendantsOutlivedParent, Cancelled, StartFailed,
            CleanupUnconfirmed, OutputIncomplete, InputIncomplete
        }

        public sealed class Result
        {
            public Outcome State { get; }
            public int? ExitCode { get; }
            public byte[] Stdout { get; internal set; }
            public byte[] Stderr { get; internal set; }
            public bool StdoutOverflow { get; internal set; }
            public bool StderrOverflow { get; internal set; }
            public double? UserCpuMs { get; internal set; }
            public double? KernelCpuMs { get; internal set; }
            public long? PeakMemoryBytes { get; internal set; }
            public string MemoryKind { get; internal set; }
            public long? MinorPageFaults { get; internal set; }
            public long? MajorPageFaults { get; internal set; }
            public long? InputBlocks { get; internal set; }
            public long? OutputBlocks { get; internal set; }
            public long? VoluntaryContextSwitches { get; internal set; }
            public long? InvoluntaryContextSwitches { get; internal set; }
            public long? PageFaults { get; internal set; }
            public long? ProcessCount { get; internal set; }
            public long? IoReadOperations { get; internal set; }
            public long? IoWriteOperations { get; internal set; }
            public long? IoOtherOperations { get; internal set; }
            public long? IoReadBytes { get; internal set; }
            public long? IoWriteBytes { get; internal set; }
            public long? IoOtherBytes { get; internal set; }

            public Result(Outcome state, int? exitCode = null)
            {
                State = state;
                ExitCode = exitCode;
            }
        }

        public ControlledProcess(ProcessStartInfo info, int seconds, int stdoutLimit, int stderrLimit,
            string shell, string worker, string workerType, string workerAssembly, byte[] input)
            : this(info, seconds, stdoutLimit, stderrLimit, shell, worker, workerType, workerAssembly, input, null, null) {}

        public ControlledProcess(ProcessStartInfo info, int seconds, int stdoutLimit, int stderrLimit,
            string shell, string worker, string workerType, string workerAssembly, byte[] input,
            string stdoutPath, string stderrPath)
        {
            work = Task.Run(() =>
            {
                try
                {
                    if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
                        return RunWindows(info, seconds * 1000, stdoutLimit, stderrLimit, input, cancellation.Token, stdoutPath, stderrPath);
                    if (RuntimeInformation.IsOSPlatform(OSPlatform.Linux) || RuntimeInformation.IsOSPlatform(OSPlatform.OSX))
                        return RunLinux(info, seconds * 1000, stdoutLimit, stderrLimit, shell, worker, workerType, workerAssembly,
                            input, cancellation.Token, stdoutPath, stderrPath);
                    return new Result(Outcome.StartFailed);
                }
                catch
                {
                    return new Result(Outcome.CleanupUnconfirmed);
                }
            });
        }

        public bool IsCompleted => work.IsCompleted;
        public void Cancel() => cancellation.Cancel();
        public Result GetResult()
        {
            return work.Wait(CleanupMilliseconds + OutputGraceMilliseconds)
                ? work.Result : new Result(Outcome.CleanupUnconfirmed);
        }

        public void Dispose()
        {
            // The operation owns its handles until bounded cleanup finishes.
            if (work.IsCompleted)
                cancellation.Dispose();
            else
                work.ContinueWith(_ => cancellation.Dispose(), TaskScheduler.Default);
        }

        private sealed class Capture
        {
            public byte[] Bytes { get; private set; }
            public bool Overflow { get; private set; }
            public Task Read { get; }

            public Capture(Stream stream, int limit, string path)
            {
                Read = stream == null ? Task.CompletedTask : Drain(stream, limit, path);
            }

            private async Task Drain(Stream stream, int limit, string path)
            {
                using (var live = string.IsNullOrEmpty(path) ? null :
                    new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.Read, 16384, true))
                using (var saved = new MemoryStream())
                {
                    var buffer = new byte[16384];
                    int count;
                    while ((count = await stream.ReadAsync(buffer, 0, buffer.Length).ConfigureAwait(false)) != 0)
                    {
                        int accepted = (int)Math.Min(count, Math.Max(0, limit - saved.Length));
                        if (accepted > 0)
                        {
                            saved.Write(buffer, 0, accepted);
                            if (live != null)
                            {
                                await live.WriteAsync(buffer, 0, accepted).ConfigureAwait(false);
                                await live.FlushAsync().ConfigureAwait(false);
                            }
                        }
                        if (accepted != count) Overflow = true;
                    }
                    if (!Overflow) Bytes = saved.ToArray();
                }
            }
        }

        private static Task SendInput(Stream stream, byte[] bytes)
        {
            if (stream == null) return Task.CompletedTask;
            // Schedule writes separately. A full pipe must not block the thread
            // enforcing the process deadline. Containment closes its readers.
            return Task.Run(async () =>
            {
                using (stream)
                    await stream.WriteAsync(bytes, 0, bytes.Length).ConfigureAwait(false);
            });
        }

        private static Result Collect(Result result, Capture stdout, Capture stderr, Task input)
        {
            if (result.State != Outcome.Finished)
            {
                // Preserve the bounded live prefix even when the command is interrupted.
                try { Task.WhenAll(stdout.Read, stderr.Read).Wait(OutputGraceMilliseconds); }
                catch (AggregateException) { }
                result.StdoutOverflow = stdout.Overflow;
                result.StderrOverflow = stderr.Overflow;
                return result;
            }
            try
            {
                Task.WhenAll(input, stdout.Read, stderr.Read).Wait(OutputGraceMilliseconds);
            }
            catch (AggregateException) { } // Classify the failed stream below.
            if (!input.IsCompletedSuccessfully) return new Result(Outcome.InputIncomplete);
            if (!stdout.Read.IsCompletedSuccessfully || !stderr.Read.IsCompletedSuccessfully)
                return new Result(Outcome.OutputIncomplete);
            result.Stdout = stdout.Bytes;
            result.Stderr = stderr.Bytes;
            result.StdoutOverflow = stdout.Overflow;
            result.StderrOverflow = stderr.Overflow;
            return result;
        }

        // Windows assigns the job at process creation, before any executable code can run.
        // The handle allowlist prevents unrelated inheritable handles entering the job.
        private static Result RunWindows(ProcessStartInfo info, int timeout, int stdoutLimit, int stderrLimit,
            byte[] input, CancellationToken cancel, string stdoutPath, string stderrPath)
        {
            using (var job = Windows.CreateJobObject(IntPtr.Zero, null))
            {
                if (job.IsInvalid || !Windows.KillOnClose(job)) return new Result(Outcome.StartFailed);
                using (var stdin = new Windows.ChildStream(-10, info.RedirectStandardInput))
                using (var stdout = new Windows.ChildStream(-11, info.RedirectStandardOutput))
                using (var stderr = new Windows.ChildStream(-12, info.RedirectStandardError))
                {
                    if (cancel.IsCancellationRequested) return new Result(Outcome.Cancelled);
                    Windows.ProcessInformation process;
                    if (!Windows.Start(info, job, stdin.Child, stdout.Child, stderr.Child, out process))
                        return new Result(Outcome.StartFailed);
                    stdin.Child.Dispose();
                    stdout.Child.Dispose();
                    stderr.Child.Dispose();
                    using (var root = new SafeWaitHandle(process.Process, true))
                    using (var thread = new SafeWaitHandle(process.Thread, true))
                    {
                        var clock = Stopwatch.StartNew();
                        var output = new Capture(stdout.Parent, stdoutLimit, stdoutPath);
                        var error = new Capture(stderr.Parent, stderrLimit, stderrPath);
                        var delivery = SendInput(stdin.Parent, input);
                        long? rootExited = null;
                        Outcome reason;
                        while (true)
                        {
                            var rootWait = Windows.WaitForSingleObject(root, 0);
                            if (cancel.IsCancellationRequested) { reason = Outcome.Cancelled; break; }
                            if (rootWait == 0)
                            {
                                int active = Windows.ActiveCount(job);
                                if (active == 0 && Windows.GetExitCodeProcess(root, out int code))
                                {
                                    var finished = new Result(Outcome.Finished, code);
                                    Windows.ReadUsage(job, finished);
                                    return Collect(finished, output, error, delivery);
                                }
                                if (active < 0) { reason = Outcome.CleanupUnconfirmed; break; }
                                if (rootExited == null) rootExited = clock.ElapsedMilliseconds;
                                if (clock.ElapsedMilliseconds - rootExited >= ExitGraceMilliseconds ||
                                    clock.ElapsedMilliseconds >= timeout)
                                {
                                    reason = Outcome.DescendantsOutlivedParent;
                                    break;
                                }
                            }
                            if (rootWait != 0 && rootWait != 258) { reason = Outcome.CleanupUnconfirmed; break; }
                            if (clock.ElapsedMilliseconds >= timeout) { reason = Outcome.TimedOut; break; }
                            Thread.Sleep(PollMilliseconds);
                        }
                        // Termination uses the owned job, never a PID or the system process tree.
                        Windows.TerminateJobObject(job, 1);
                        var cleanup = Stopwatch.StartNew();
                        while (cleanup.ElapsedMilliseconds < CleanupMilliseconds)
                        {
                            if (Windows.ActiveCount(job) == 0) return Collect(new Result(reason), output, error, delivery);
                            Thread.Sleep(PollMilliseconds);
                        }
                        return Collect(new Result(Outcome.CleanupUnconfirmed), output, error, delivery);
                    }
                }
            }
        }

        public sealed class LinuxRequest
        {
            public string Path { get; set; }
            public string[] Arguments { get; set; }
            public string[] Environment { get; set; }
            public int Timeout { get; set; }
            public bool RedirectInput { get; set; }
        }

        // The Linux worker inherits the original stdio, with optional output pipes. A
        // separate control pipe carries only setup and the outcome, and closes on host exit.
        private static Result RunLinux(ProcessStartInfo info, int timeout, int stdoutLimit, int stderrLimit,
            string shell, string workerPath, string workerType, string workerAssembly, byte[] input, CancellationToken cancel,
            string stdoutPath, string stderrPath)
        {
            // Linux domain sockets have a short path limit. The private control
            // socket uses a randomized absolute path so the target keeps its TMPDIR.
            string name = "/tmp/.cirnet-process-" + Guid.NewGuid().ToString("N");
            using (var control = new NamedPipeServerStream(name, PipeDirection.InOut, 1,
                PipeTransmissionMode.Byte, PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly))
            using (var worker = new Process())
            {
                worker.StartInfo = new ProcessStartInfo(shell)
                {
                    WorkingDirectory = info.WorkingDirectory,
                    UseShellExecute = false,
                    RedirectStandardInput = info.RedirectStandardInput,
                    RedirectStandardOutput = info.RedirectStandardOutput,
                    RedirectStandardError = info.RedirectStandardError
                };
                if (info.RedirectStandardInput) worker.StartInfo.StandardInputEncoding = new UTF8Encoding(false);
                worker.StartInfo.Environment["CIRNET_PROCESS_WORKER_TYPE"] = workerType;
                worker.StartInfo.Environment["CIRNET_PROCESS_WORKER_ASSEMBLY"] = workerAssembly;
                foreach (var argument in new[] { "-NoLogo", "-NoProfile", "-NonInteractive", "-File", workerPath, "-PipeName", name })
                    worker.StartInfo.ArgumentList.Add(argument);

                var connection = control.WaitForConnectionAsync();
                if (cancel.IsCancellationRequested) return new Result(Outcome.Cancelled);
                try { if (!worker.Start()) return new Result(Outcome.StartFailed); }
                catch (System.ComponentModel.Win32Exception) { return new Result(Outcome.StartFailed); }
                var output = new Capture(info.RedirectStandardOutput ? worker.StandardOutput.BaseStream : null, stdoutLimit, stdoutPath);
                var error = new Capture(info.RedirectStandardError ? worker.StandardError.BaseStream : null, stderrLimit, stderrPath);
                var startup = Stopwatch.StartNew();
                while (!connection.IsCompleted && !worker.HasExited && !cancel.IsCancellationRequested &&
                    startup.ElapsedMilliseconds < StartupMilliseconds)
                    Thread.Sleep(PollMilliseconds);
                if (!connection.IsCompletedSuccessfully || cancel.IsCancellationRequested)
                {
                    // No request was sent, so only the owned bootstrap worker can be running.
                    // Closing an unconnected pipe does not stop a worker still trying to connect.
                    control.Dispose();
                    try { worker.Kill(); }
                    catch (InvalidOperationException) { } // The worker may have already exited.
                    if (!worker.WaitForExit(CleanupMilliseconds)) return Collect(new Result(Outcome.CleanupUnconfirmed),output,error,Task.CompletedTask);
                    return Collect(new Result(cancel.IsCancellationRequested ? Outcome.Cancelled : Outcome.StartFailed),
                        output,error,Task.CompletedTask);
                }

                var request = new LinuxRequest
                {
                    Path = info.FileName,
                    Arguments = info.ArgumentList.ToArray(),
                    Environment = info.Environment.Select(entry => entry.Key + "=" + entry.Value).ToArray(),
                    Timeout = timeout,
                    RedirectInput = info.RedirectStandardInput
                };
                byte[] payload = Encoding.UTF8.GetBytes(JsonSerializer.Serialize(request) + "\n");
                try
                {
                    using (var exchange = CancellationTokenSource.CreateLinkedTokenSource(cancel))
                    {
                        exchange.CancelAfter(Math.Max(1, StartupMilliseconds - (int)startup.ElapsedMilliseconds));
                        control.WriteAsync(payload, 0, payload.Length, exchange.Token).GetAwaiter().GetResult();
                    }
                    var delivery = SendInput(info.RedirectStandardInput ? worker.StandardInput.BaseStream : null, input);
                    var reply = ReadReply(control, cancel);
                    var elapsed = Stopwatch.StartNew();
                    while (!reply.IsCompleted && !cancel.IsCancellationRequested &&
                        elapsed.ElapsedMilliseconds < timeout + CleanupMilliseconds + 1000)
                        Thread.Sleep(PollMilliseconds);
                    if (reply.IsCompletedSuccessfully && !cancel.IsCancellationRequested)
                    {
                        var result = reply.Result;
                        if (!worker.WaitForExit(OutputGraceMilliseconds)) return Collect(new Result(Outcome.CleanupUnconfirmed),output,error,delivery);
                        return Collect(result, output, error, delivery);
                    }
                }
                catch (OperationCanceledException) { }
                catch (IOException) { }

                control.Dispose();
                bool stopped = worker.WaitForExit(CleanupMilliseconds) && worker.ExitCode == 0;
                return Collect(new Result(stopped && cancel.IsCancellationRequested ? Outcome.Cancelled : Outcome.CleanupUnconfirmed),
                    output,error,Task.CompletedTask);
            }
        }

        private static async Task<Result> ReadReply(Stream control, CancellationToken cancel)
        {
            var reply = new byte[80];
            int offset = 0;
            while (offset < reply.Length)
            {
                int count = await control.ReadAsync(reply, offset, reply.Length - offset, cancel).ConfigureAwait(false);
                if (count == 0) throw new EndOfStreamException();
                offset += count;
            }
            var outcome = (Outcome)BitConverter.ToInt32(reply, 0);
            if (!Enum.IsDefined(typeof(Outcome), outcome)) throw new IOException("Invalid process worker response.");
            var result = new Result(outcome, outcome == Outcome.Finished ? (int?)BitConverter.ToInt32(reply, 4) : null);
            if (outcome == Outcome.Finished)
            {
                double user = BitConverter.ToDouble(reply, 8), kernel = BitConverter.ToDouble(reply, 16);
                long peak = BitConverter.ToInt64(reply, 24);
                if (!double.IsNaN(user) && !double.IsInfinity(user) && user >= 0) result.UserCpuMs = user;
                if (!double.IsNaN(kernel) && !double.IsInfinity(kernel) && kernel >= 0) result.KernelCpuMs = kernel;
                if (peak > 0) { result.PeakMemoryBytes = peak; result.MemoryKind = "linux-max-child-rss"; }
                result.MinorPageFaults = NonnegativeCounter(BitConverter.ToInt64(reply, 32));
                result.MajorPageFaults = NonnegativeCounter(BitConverter.ToInt64(reply, 40));
                result.InputBlocks = NonnegativeCounter(BitConverter.ToInt64(reply, 48));
                result.OutputBlocks = NonnegativeCounter(BitConverter.ToInt64(reply, 56));
                result.VoluntaryContextSwitches = NonnegativeCounter(BitConverter.ToInt64(reply, 64));
                result.InvoluntaryContextSwitches = NonnegativeCounter(BitConverter.ToInt64(reply, 72));
            }
            return result;
        }

        private static long? NonnegativeCounter(long value) => value >= 0 ? (long?)value : null;
        private static long? UnsignedCounter(ulong value) => value <= long.MaxValue ? (long?)value : null;

        public static int RunLinuxWorker(string name)
        {
            // Subreaping keeps all orphaned descendants in this isolated worker,
            // including descendants that change sessions or process groups.
            bool isolated = RuntimeInformation.IsOSPlatform(OSPlatform.OSX) || (Linux.setsid() >= 0 && Linux.prctl(36, 1, 0, 0, 0) == 0);
            using (var control = new NamedPipeClientStream(".", name, PipeDirection.InOut,
                PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly))
            using (var configuration = new StreamReader(control, new UTF8Encoding(false), false, 4096, true))
            {
                try { control.Connect(StartupMilliseconds); }
                catch (TimeoutException) { return 0; }
                string line = configuration.ReadLine();
                if (line == null) return 0;
                var request = JsonSerializer.Deserialize<LinuxRequest>(line);
                var signal = new byte[1];
                var disconnect = control.ReadAsync(signal, 0, signal.Length);
                var result = isolated ? Linux.Run(request, disconnect) : new Result(Outcome.StartFailed);
                if (!disconnect.IsCompleted)
                {
                    try
                    {
                        var reply = new byte[80];
                        Buffer.BlockCopy(BitConverter.GetBytes((int)result.State), 0, reply, 0, 4);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.ExitCode.GetValueOrDefault()), 0, reply, 4, 4);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.UserCpuMs ?? double.NaN), 0, reply, 8, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.KernelCpuMs ?? double.NaN), 0, reply, 16, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.PeakMemoryBytes ?? -1L), 0, reply, 24, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.MinorPageFaults ?? -1L), 0, reply, 32, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.MajorPageFaults ?? -1L), 0, reply, 40, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.InputBlocks ?? -1L), 0, reply, 48, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.OutputBlocks ?? -1L), 0, reply, 56, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.VoluntaryContextSwitches ?? -1L), 0, reply, 64, 8);
                        Buffer.BlockCopy(BitConverter.GetBytes(result.InvoluntaryContextSwitches ?? -1L), 0, reply, 72, 8);
                        control.Write(reply, 0, reply.Length);
                    }
                    catch (IOException) { } // The controller may have exited after the disconnect check.
                }
                return result.State == Outcome.CleanupUnconfirmed ? 3 : 0;
            }
        }

        private static class Linux
        {
            private const int NoChildren = 10;
            private const int Interrupted = 4;

            [DllImport("libc", SetLastError = true)] internal static extern int setsid();
            [DllImport("libc", SetLastError = true)] internal static extern int prctl(int option, ulong a, ulong b, ulong c, ulong d);
            [DllImport("libc", SetLastError = true)] private static extern int waitpid(int pid, out int status, int options);
            [DllImport("libc", SetLastError = true)] private static extern int kill(int pid, int signal);
            [DllImport("libc")] private static extern int posix_spawn(out int pid,
                [MarshalAs(UnmanagedType.LPUTF8Str)] string path, IntPtr actions, IntPtr attributes, IntPtr argv, IntPtr envp);
            [DllImport("libc")] private static extern int close(int fd);

            [StructLayout(LayoutKind.Sequential)]
            private struct ResourceUsage
            {
                public IntPtr UserSeconds, UserMicroseconds, KernelSeconds, KernelMicroseconds;
                public IntPtr MaxRss, SharedMemory, UnsharedData, UnsharedStack, MinorFaults, MajorFaults,
                    Swaps, InputBlocks, OutputBlocks, SentMessages, ReceivedMessages, Signals,
                    VoluntarySwitches, InvoluntarySwitches;
            }

            [DllImport("libc", SetLastError = true)]
            private static extern int getrusage(int who, out ResourceUsage usage);

            private static void ReadUsage(Result result)
            {
                // This dedicated worker has reaped all of its target children. Linux
                // reports their cumulative CPU time and largest child RSS, in KiB.
                if (getrusage(-1, out var usage) != 0) return;
                result.UserCpuMs = usage.UserSeconds.ToInt64() * 1000.0 + usage.UserMicroseconds.ToInt64() / 1000.0;
                result.KernelCpuMs = usage.KernelSeconds.ToInt64() * 1000.0 + usage.KernelMicroseconds.ToInt64() / 1000.0;
                result.MinorPageFaults = NonnegativeCounter(usage.MinorFaults.ToInt64());
                result.MajorPageFaults = NonnegativeCounter(usage.MajorFaults.ToInt64());
                result.InputBlocks = NonnegativeCounter(usage.InputBlocks.ToInt64());
                result.OutputBlocks = NonnegativeCounter(usage.OutputBlocks.ToInt64());
                result.VoluntaryContextSwitches = NonnegativeCounter(usage.VoluntarySwitches.ToInt64());
                result.InvoluntaryContextSwitches = NonnegativeCounter(usage.InvoluntarySwitches.ToInt64());
                long peak = usage.MaxRss.ToInt64();
                if (peak > 0 && peak <= long.MaxValue / 1024)
                {
                    result.PeakMemoryBytes = peak * 1024;
                    result.MemoryKind = "linux-max-child-rss";
                }
            }

            private sealed class Utf8Vector : IDisposable
            {
                private readonly IntPtr[] strings;
                public IntPtr Pointer { get; }

                public Utf8Vector(string[] values)
                {
                    strings = new IntPtr[values.Length + 1];
                    Pointer = Marshal.AllocHGlobal(strings.Length * IntPtr.Size);
                    try
                    {
                        for (int i = 0; i < values.Length; i++) strings[i] = Marshal.StringToCoTaskMemUTF8(values[i]);
                        Marshal.Copy(strings, 0, Pointer, strings.Length);
                    }
                    catch { Dispose(); throw; }
                }

                public void Dispose()
                {
                    foreach (var pointer in strings) Marshal.FreeCoTaskMem(pointer);
                    Marshal.FreeHGlobal(Pointer);
                }
            }

            private static bool Reap(int root, ref int? exitCode)
            {
                // Only this worker waits for its children. ECHILD proves that it has
                // reaped the root and every descendant it adopted.
                for (int attempts = 0; attempts < 256; attempts++)
                {
                    int pid = waitpid(-1, out int status, 1);
                    if (pid == 0) return false;
                    if (pid < 0)
                    {
                        int error = Marshal.GetLastWin32Error();
                        if (error == NoChildren) return true;
                        if (error == Interrupted) continue;
                        throw new IOException("Could not inspect owned child processes.");
                    }
                    if (pid == root)
                        exitCode = (status & 127) == 0 ? (status >> 8) & 255 : 128 + (status & 127);
                }
                return false;
            }

            private static void TerminateChildren()
            {
                foreach (var task in Directory.EnumerateDirectories("/proc/self/task"))
                {
                    string contents;
                    try { contents = File.ReadAllText(Path.Combine(task, "children")); }
                    catch (FileNotFoundException) { continue; }
                    catch (DirectoryNotFoundException) { continue; }
                    foreach (var identifier in contents.Split(' ', StringSplitOptions.RemoveEmptyEntries))
                    {
                        // A direct child cannot reuse its PID before this worker reaps it.
                        if (int.TryParse(identifier, out int pid) && pid > 0) kill(pid, 9);
                    }
                }
            }

            // Darwin has no child subreaper. Create the group before exec and keep
            // the leader waitable until the last group signal to prevent PID reuse.
            [DllImport("libc")] private static extern int posix_spawnattr_init(out IntPtr attr);
            [DllImport("libc")] private static extern int posix_spawnattr_destroy(ref IntPtr attr);
            [DllImport("libc")] private static extern int posix_spawnattr_setflags(ref IntPtr attr, short flags);
            [DllImport("libc")] private static extern int posix_spawnattr_setpgroup(ref IntPtr attr, int group);
            [DllImport("libc", EntryPoint = "posix_spawn")]
            private static extern int SpawnGroup(out int pid, [MarshalAs(UnmanagedType.LPUTF8Str)] string path,
                IntPtr actions, ref IntPtr attr, IntPtr argv, IntPtr envp);
            [StructLayout(LayoutKind.Sequential, Size = 128)]
            private struct DarwinSignal { public int Signo, Error, Code, Pid; }
            [DllImport("libc", SetLastError = true)]
            private static extern int waitid(int type, int pid, ref DarwinSignal signal, int options);
            [DllImport("/usr/lib/libproc.dylib")]
            private static extern int proc_listpids(uint type, int group, [Out] int[] buffer, int bytes);

            private static Result RunDarwin(LinuxRequest request, Task disconnect, IntPtr argv, IntPtr envp)
            {
                int root;
                if (posix_spawnattr_init(out var attr) != 0) return new Result(Outcome.StartFailed);
                try
                {
                    const short SetProcessGroup = 2;
                    if (posix_spawnattr_setflags(ref attr, SetProcessGroup) != 0 ||
                        posix_spawnattr_setpgroup(ref attr, 0) != 0 ||
                        SpawnGroup(out root, request.Path, IntPtr.Zero, ref attr, argv, envp) != 0)
                        return new Result(Outcome.StartFailed);
                }
                finally { posix_spawnattr_destroy(ref attr); }
                if (request.RedirectInput) close(0);
                var clock = Stopwatch.StartNew();
                var members = new int[16];
                long? exited = null;
                var reason = Outcome.CleanupUnconfirmed;
                const int ByPid = 1, ExitedNoHangNoWait = 4 | 1 | 32;
                const uint ProcessGroupOnly = 2;
                while (true)
                {
                    if (disconnect.IsCompleted) { reason = Outcome.Cancelled; break; }
                    var signal = new DarwinSignal();
                    if (waitid(ByPid, root, ref signal, ExitedNoHangNoWait) != 0)
                    {
                        if (Marshal.GetLastWin32Error() == Interrupted) continue;
                        break;
                    }
                    if (signal.Pid == root)
                    {
                        exited ??= clock.ElapsedMilliseconds;
                        int bytes = proc_listpids(ProcessGroupOnly, root, members, members.Length * sizeof(int));
                        if (bytes < 0) break;
                        if (!members.Take(bytes / sizeof(int)).Any(pid => pid > 0 && pid != root))
                        {
                            reason = Outcome.Finished;
                            break;
                        }
                        if (clock.ElapsedMilliseconds - exited.Value >= ExitGraceMilliseconds)
                        {
                            reason = Outcome.DescendantsOutlivedParent;
                            break;
                        }
                    }
                    if (clock.ElapsedMilliseconds >= request.Timeout) { reason = Outcome.TimedOut; break; }
                    Thread.Sleep(PollMilliseconds);
                }

                if (reason != Outcome.Finished) kill(-root, 9);
                clock.Restart();
                int? code = null;
                while (clock.ElapsedMilliseconds < CleanupMilliseconds)
                {
                    if (!code.HasValue && waitpid(root, out int status, 1) == root)
                        code = (status & 127) == 0 ? (status >> 8) & 255 : 128 + (status & 127);
                    if (code.HasValue && kill(-root, 0) < 0 && Marshal.GetLastWin32Error() == 3)
                        return new Result(reason, reason == Outcome.Finished ? code : null);
                    Thread.Sleep(PollMilliseconds);
                }
                return new Result(Outcome.CleanupUnconfirmed);
            }

            internal static Result Run(LinuxRequest request, Task disconnect)
            {
                var clock = Stopwatch.StartNew();
                int root;
                using (var argv = new Utf8Vector(new[] { request.Path }.Concat(request.Arguments).ToArray()))
                using (var envp = new Utf8Vector(request.Environment))
                {
                    if (disconnect.IsCompleted) return new Result(Outcome.Cancelled);
                    if (RuntimeInformation.IsOSPlatform(OSPlatform.OSX)) return RunDarwin(request, disconnect, argv.Pointer, envp.Pointer);
                    if (posix_spawn(out root, request.Path, IntPtr.Zero, IntPtr.Zero, argv.Pointer, envp.Pointer) != 0)
                        return new Result(Outcome.StartFailed);
                }
                // Only the target tree should hold the read end. Otherwise the
                // controller could keep writing after the target exits.
                if (request.RedirectInput) close(0);
                int? exitCode = null;
                long? rootExited = null;
                var reason = Outcome.CleanupUnconfirmed;
                try
                {
                    while (true)
                    {
                        if (disconnect.IsCompleted) { reason = Outcome.Cancelled; break; }
                        bool empty = Reap(root, ref exitCode);
                        if (empty && exitCode.HasValue)
                        {
                            var finished = new Result(Outcome.Finished, exitCode);
                            ReadUsage(finished);
                            return finished;
                        }
                        if (exitCode.HasValue)
                        {
                            if (rootExited == null) rootExited = clock.ElapsedMilliseconds;
                            if (clock.ElapsedMilliseconds - rootExited >= ExitGraceMilliseconds ||
                                clock.ElapsedMilliseconds >= request.Timeout)
                            {
                                reason = Outcome.DescendantsOutlivedParent;
                                break;
                            }
                        }
                        if (clock.ElapsedMilliseconds >= request.Timeout) { reason = Outcome.TimedOut; break; }
                        Thread.Sleep(PollMilliseconds);
                    }
                }
                catch (IOException) { }

                // Killing direct children causes any remaining descendants to be
                // reparented to this worker. Repeat until waitpid proves none remain.
                var cleanup = Stopwatch.StartNew();
                while (cleanup.ElapsedMilliseconds < CleanupMilliseconds)
                {
                    try
                    {
                        TerminateChildren();
                        if (Reap(root, ref exitCode)) return new Result(reason);
                    }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                    Thread.Sleep(PollMilliseconds);
                }
                return new Result(Outcome.CleanupUnconfirmed);
            }
        }

        private static class Windows
        {
            private const uint Inherit = 2;
            private const uint StartUseHandles = 0x100;
            private const uint ExtendedStartupInfo = 0x80000;
            private const uint UnicodeEnvironment = 0x400;
            private const int JobBasicAccounting = 1;
            private const int JobBasicAndIoAccounting = 8;
            private const int JobExtendedLimits = 9;
            private const int JobKillOnClose = 0x2000;
            private static readonly IntPtr HandleList = new IntPtr(0x20002);
            private static readonly IntPtr JobList = new IntPtr(0x2000D);

            [StructLayout(LayoutKind.Sequential)]
            private struct SecurityAttributes
            {
                public int Length;
                public IntPtr Descriptor;
                public int InheritHandle;
            }

            [StructLayout(LayoutKind.Sequential)]
            internal struct ProcessInformation
            {
                public IntPtr Process, Thread;
                public uint ProcessId, ThreadId;
            }

            [StructLayout(LayoutKind.Sequential)]
            private struct StartupInfo
            {
                public uint Size;
                public IntPtr Reserved, Desktop, Title;
                public uint X, Y, XSize, YSize, XChars, YChars, Fill, Flags;
                public ushort Show, ReservedSize;
                public IntPtr ReservedBytes, Stdin, Stdout, Stderr;
            }

            [StructLayout(LayoutKind.Sequential)]
            private struct StartupInfoEx
            {
                public StartupInfo Startup;
                public IntPtr Attributes;
            }

            [StructLayout(LayoutKind.Sequential)]
            private struct BasicLimitInformation
            {
                public long PerProcessTime, PerJobTime;
                public int LimitFlags;
                public UIntPtr MinimumWorkingSet, MaximumWorkingSet;
                public uint ActiveProcessLimit;
                public UIntPtr Affinity;
                public uint PriorityClass, SchedulingClass;
            }

            [StructLayout(LayoutKind.Sequential)]
            private struct ExtendedLimitInformation
            {
                public BasicLimitInformation Basic;
                public ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes;
                public UIntPtr ProcessMemory, JobMemory, PeakProcess, PeakJob;
            }

            [StructLayout(LayoutKind.Sequential)]
            private struct BasicAccounting
            {
                public long UserTime, KernelTime, ThisPeriodUserTime, ThisPeriodKernelTime;
                public uint TotalPageFaults, TotalProcesses, ActiveProcesses, TotalTerminated;
            }

            [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
            internal static extern SafeWaitHandle CreateJobObject(IntPtr attributes, string name);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool SetInformationJobObject(SafeWaitHandle job, int infoClass, ref ExtendedLimitInformation info, int length);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool QueryInformationJobObject(SafeWaitHandle job, int infoClass, out BasicAccounting info, int length, IntPtr returned);
            [StructLayout(LayoutKind.Sequential)]
            private struct BasicAndIoAccounting
            {
                public BasicAccounting Basic;
                public ulong ReadOperations, WriteOperations, OtherOperations, ReadBytes, WriteBytes, OtherBytes;
            }

            [DllImport("kernel32.dll", EntryPoint = "QueryInformationJobObject", SetLastError = true)]
            private static extern bool QueryIoJobInformation(SafeWaitHandle job, int infoClass, out BasicAndIoAccounting info, int length, IntPtr returned);
            [DllImport("kernel32.dll", EntryPoint = "QueryInformationJobObject", SetLastError = true)]
            private static extern bool QueryExtendedJobInformation(SafeWaitHandle job, int infoClass, out ExtendedLimitInformation info, int length, IntPtr returned);
            [DllImport("kernel32.dll", SetLastError = true)]
            internal static extern bool TerminateJobObject(SafeWaitHandle job, uint exitCode);
            [DllImport("kernel32.dll", SetLastError = true)]
            internal static extern uint WaitForSingleObject(SafeWaitHandle handle, uint milliseconds);
            [DllImport("kernel32.dll", SetLastError = true)]
            internal static extern bool GetExitCodeProcess(SafeWaitHandle process, out int exitCode);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool CreatePipe(out SafeFileHandle read, out SafeFileHandle write, ref SecurityAttributes attributes, uint size);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool SetHandleInformation(SafeFileHandle handle, uint mask, uint flags);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern IntPtr GetStdHandle(int kind);
            [DllImport("kernel32.dll")]
            private static extern IntPtr GetCurrentProcess();
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool DuplicateHandle(IntPtr source, IntPtr handle, IntPtr target, out SafeFileHandle output,
                uint access, bool inherit, uint options);
            [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
            private static extern SafeFileHandle CreateFile(string filename, uint access, uint share, ref SecurityAttributes attributes,
                uint disposition, uint flags, IntPtr template);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool InitializeProcThreadAttributeList(IntPtr attributes, int count, int flags, ref IntPtr size);
            [DllImport("kernel32.dll", SetLastError = true)]
            private static extern bool UpdateProcThreadAttribute(IntPtr attributes, uint flags, IntPtr attribute, IntPtr value,
                IntPtr size, IntPtr previous, IntPtr returned);
            [DllImport("kernel32.dll")]
            private static extern void DeleteProcThreadAttributeList(IntPtr attributes);
            [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
            private static extern bool CreateProcess(string application, StringBuilder commandLine, IntPtr processAttributes,
                IntPtr threadAttributes, bool inheritHandles, uint creationFlags, IntPtr environment, string directory,
                ref StartupInfoEx startup, out ProcessInformation process);

            internal static bool KillOnClose(SafeWaitHandle job)
            {
                var limits = new ExtendedLimitInformation { Basic = new BasicLimitInformation { LimitFlags = JobKillOnClose } };
                return SetInformationJobObject(job, JobExtendedLimits, ref limits, Marshal.SizeOf<ExtendedLimitInformation>());
            }

            internal static void ReadUsage(SafeWaitHandle job, Result result)
            {
                // Job accounting includes all assigned processes, even after exit.
                if (QueryInformationJobObject(job, JobBasicAccounting, out var accounting, Marshal.SizeOf<BasicAccounting>(), IntPtr.Zero))
                {
                    result.UserCpuMs = accounting.UserTime / 10000.0;
                    result.KernelCpuMs = accounting.KernelTime / 10000.0;
                    result.PageFaults = accounting.TotalPageFaults;
                    result.ProcessCount = accounting.TotalProcesses;
                }
                if (QueryIoJobInformation(job, JobBasicAndIoAccounting, out var io, Marshal.SizeOf<BasicAndIoAccounting>(), IntPtr.Zero))
                {
                    result.IoReadOperations = UnsignedCounter(io.ReadOperations);
                    result.IoWriteOperations = UnsignedCounter(io.WriteOperations);
                    result.IoOtherOperations = UnsignedCounter(io.OtherOperations);
                    result.IoReadBytes = UnsignedCounter(io.ReadBytes);
                    result.IoWriteBytes = UnsignedCounter(io.WriteBytes);
                    result.IoOtherBytes = UnsignedCounter(io.OtherBytes);
                }
                if (QueryExtendedJobInformation(job, JobExtendedLimits, out var limits, Marshal.SizeOf<ExtendedLimitInformation>(), IntPtr.Zero))
                {
                    ulong peak = limits.PeakJob.ToUInt64();
                    if (peak > 0 && peak <= long.MaxValue)
                    {
                        result.PeakMemoryBytes = (long)peak;
                        result.MemoryKind = "windows-job-peak-commit";
                    }
                }
            }

            internal static int ActiveCount(SafeWaitHandle job)
            {
                return QueryInformationJobObject(job, JobBasicAccounting, out var accounting, Marshal.SizeOf<BasicAccounting>(), IntPtr.Zero)
                    ? (int)accounting.ActiveProcesses : -1;
            }

            internal sealed class ChildStream : IDisposable
            {
                public SafeFileHandle Child { get; }
                public Stream Parent { get; }

                public ChildStream(int kind, bool redirect)
                {
                    var inheritable = new SecurityAttributes { Length = Marshal.SizeOf<SecurityAttributes>(), InheritHandle = 1 };
                    if (redirect)
                    {
                        if (!CreatePipe(out var read, out var write, ref inheritable, 0))
                            throw new IOException("Could not allocate redirected pipes.");
                        bool input = kind == -10;
                        Child = input ? read : write;
                        var parent = input ? write : read;
                        try
                        {
                            if (!SetHandleInformation(parent, 1, 0)) throw new IOException("Could not isolate a pipe handle.");
                            Parent = new FileStream(parent, input ? FileAccess.Write : FileAccess.Read, input ? 1 : 4096, false);
                        }
                        catch { read.Dispose(); write.Dispose(); throw; }
                        return;
                    }

                    var current = GetCurrentProcess();
                    if (DuplicateHandle(current, GetStdHandle(kind), current, out var copy, 0, true, Inherit))
                        Child = copy;
                    else
                    {
                        copy.Dispose();
                        uint access = kind == -10 ? 0x80000000u : 0x40000000u;
                        Child = CreateFile("NUL", access, 3, ref inheritable, 3, 0, IntPtr.Zero);
                        if (Child.IsInvalid)
                        {
                            Child.Dispose();
                            throw new IOException("Could not open an inherited standard stream.");
                        }
                    }
                }

                public void Dispose()
                {
                    Child.Dispose();
                    Parent?.Dispose();
                }
            }

            private static string QuoteArgument(string argument)
            {
                // Match ProcessStartInfo argument quoting, including bare switches
                // for tools such as cmd.exe that interpret the command line themselves.
                if (argument.Length > 0 && !argument.Any(character => char.IsWhiteSpace(character) || character == '"'))
                    return argument;
                var text = new StringBuilder("\"");
                int slashes = 0;
                foreach (char character in argument)
                {
                    if (character == '\\') { slashes++; continue; }
                    text.Append('\\', character == '"' ? slashes * 2 + 1 : slashes);
                    text.Append(character);
                    slashes = 0;
                }
                text.Append('\\', slashes * 2);
                return text.Append('"').ToString();
            }

            internal static bool Start(ProcessStartInfo info, SafeWaitHandle job, SafeFileHandle stdin,
                SafeFileHandle stdout, SafeFileHandle stderr, out ProcessInformation process)
            {
                process = default;
                var commandLine = new StringBuilder().Append('"').Append(info.FileName).Append('"');
                foreach (var argument in info.ArgumentList)
                    commandLine.Append(' ').Append(QuoteArgument(argument));
                string environment = string.Join("\0", info.Environment.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase)
                    .Select(pair => pair.Key + "=" + pair.Value)) + "\0\0";
                var size = IntPtr.Zero;
                InitializeProcThreadAttributeList(IntPtr.Zero, 2, 0, ref size);
                if (size == IntPtr.Zero) return false;
                var list = Marshal.AllocHGlobal(size);
                var handles = Marshal.AllocHGlobal(IntPtr.Size * 4);
                var environmentBlock = Marshal.StringToHGlobalUni(environment);
                try
                {
                    if (!InitializeProcThreadAttributeList(list, 2, 0, ref size)) return false;
                    try
                    {
                        Marshal.Copy(new[] { stdin.DangerousGetHandle(), stdout.DangerousGetHandle(),
                            stderr.DangerousGetHandle(), job.DangerousGetHandle() }, 0, handles, 4);
                        if (!UpdateProcThreadAttribute(list, 0, HandleList, handles, new IntPtr(IntPtr.Size * 3), IntPtr.Zero, IntPtr.Zero) ||
                            !UpdateProcThreadAttribute(list, 0, JobList, IntPtr.Add(handles, IntPtr.Size * 3),
                                new IntPtr(IntPtr.Size), IntPtr.Zero, IntPtr.Zero)) return false;
                        var startup = new StartupInfoEx
                        {
                            Startup = new StartupInfo
                            {
                                Size = (uint)Marshal.SizeOf<StartupInfoEx>(), Flags = StartUseHandles,
                                Stdin = stdin.DangerousGetHandle(), Stdout = stdout.DangerousGetHandle(), Stderr = stderr.DangerousGetHandle()
                            },
                            Attributes = list
                        };
                        return CreateProcess(info.FileName, commandLine, IntPtr.Zero, IntPtr.Zero, true,
                            ExtendedStartupInfo | UnicodeEnvironment, environmentBlock, info.WorkingDirectory, ref startup, out process);
                    }
                    finally { DeleteProcThreadAttributeList(list); }
                }
                finally
                {
                    Marshal.FreeHGlobal(environmentBlock);
                    Marshal.FreeHGlobal(handles);
                    Marshal.FreeHGlobal(list);
                }
            }
        }
    }
}
