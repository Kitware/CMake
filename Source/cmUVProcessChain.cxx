/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmUVProcessChain.h"

#include <array>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <istream> // IWYU pragma: keep
#include <memory>
#include <optional>
#include <utility>

#include <cm3p/uv.h>

#include "cmsys/Process.h"

#include "cm_fileno.hxx"

#include "cmUVHandlePtr.h"
#include "cmUVPipe.h"

#ifdef _WIN32
#  include <windows.h>
#endif

struct cmUVProcessChain::Impl
{
  Impl(cmUVProcessChainBuilder const* builder);

  struct ProcessData
  {
    Impl* Chain = nullptr;
    cm::uv_process_ptr Process;
    Status ProcessStatus;

    ProcessData(Impl* chain)
      : Chain(chain)
    {
    }

#ifdef _WIN32
    HANDLE NativeProcessHandle = nullptr;

    ~ProcessData()
    {
      if (this->NativeProcessHandle) {
        CloseHandle(this->NativeProcessHandle);
      }
    }
#endif

    void Finish();
  };

  bool Valid = false;

  cm::uv_loop_ptr BuiltinLoop;
  uv_loop_t* Loop;

  cm::uv_stream_ptr StdOutStream;
  cm::uv_stream_ptr StdErrStream;

  unsigned int ProcessesCompleted = 0;
  std::vector<std::unique_ptr<ProcessData>> Processes;

  struct SpawnStdio
  {
    cm::uv_pipe_ptr ParentStdOut;
    cm::uv_pipe_ptr ParentStdErr;
    std::vector<cm::uv_pipe_ptr> ChildPipes;
    std::vector<uv_stdio_container_t> ChildStdIn;
    std::vector<uv_stdio_container_t> ChildStdOut;
    uv_stdio_container_t ChildStdErr{};
  };

  static std::optional<SpawnStdio> MakeStdio(
    cmUVProcessChainBuilder const* builder, uv_loop_t* loop);
  std::unique_ptr<ProcessData> SpawnProcess(
    cmUVProcessChainBuilder const* builder,
    cmUVProcessChainBuilder::ProcessConfiguration const& config,
    std::array<uv_stdio_container_t, 3> const& stdio);

  bool Wait(std::optional<cmDuration> waitTimeout);

  void Terminate();
};

cmUVProcessChainBuilder::cmUVProcessChainBuilder() = default;

cmUVProcessChainBuilder& cmUVProcessChainBuilder::AddCommand(
  std::vector<std::string> arguments)
{
  if (!arguments.empty()) {
    this->Processes.emplace_back();
    this->Processes.back().Arguments = std::move(arguments);
  }
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetBuiltinLoop()
{
  this->Loop = nullptr;
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetExternalLoop(
  uv_loop_t& loop)
{
  this->Loop = &loop;
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetNoStream(Stream stdio)
{
  switch (stdio) {
    case Stream_INPUT:
    case Stream_OUTPUT:
    case Stream_ERROR: {
      this->Stdio[stdio].Type = None;
      break;
    }
  }
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetBuiltinStream(
  Stream stdio)
{
  switch (stdio) {
    case Stream_INPUT:
      // FIXME
      break;

    case Stream_OUTPUT:
    case Stream_ERROR: {
      this->Stdio[stdio].Type = Builtin;
      break;
    }
  }
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetExternalStream(
  Stream stdio, int fd)
{
  switch (stdio) {
    case Stream_INPUT:
    case Stream_OUTPUT:
    case Stream_ERROR: {
      this->Stdio[stdio].Type = External;
      this->Stdio[stdio].FileDescriptor = fd;
      break;
    }
  }
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetExternalStream(
  Stream stdio, FILE* stream)
{
  int fd = cm_fileno(stream);
  if (fd >= 0) {
    return this->SetExternalStream(stdio, fd);
  }
  return this->SetNoStream(stdio);
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetMergedBuiltinStreams()
{
  this->MergedBuiltinStreams = true;
  return this->SetBuiltinStream(Stream_OUTPUT).SetBuiltinStream(Stream_ERROR);
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetWorkingDirectory(
  std::string dir)
{
  this->WorkingDirectory = std::move(dir);
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetEnvironment(
  std::vector<std::string> env)
{
  this->Environment = std::move(env);
  return *this;
}

cmUVProcessChainBuilder& cmUVProcessChainBuilder::SetDetached()
{
  this->Detached = true;
  return *this;
}

uv_loop_t* cmUVProcessChainBuilder::GetLoop() const
{
  return this->Loop;
}

cmUVProcessChain cmUVProcessChainBuilder::Start() const
{
  return cmUVProcessChain(this);
}

cmUVProcessChain::Impl::Impl(cmUVProcessChainBuilder const* builder)
  : Loop(builder->Loop)
{
  if (builder->Processes.empty()) {
    return;
  }

  if (!this->Loop) {
    this->BuiltinLoop.init();
    this->Loop = this->BuiltinLoop;
  }

  std::optional<SpawnStdio> spawnStdio = MakeStdio(builder, this->Loop);
  if (!spawnStdio) {
    return;
  }

  this->Processes.reserve(builder->Processes.size());
  for (std::size_t i = 0; i < builder->Processes.size(); ++i) {
    std::array<uv_stdio_container_t, 3> stdio{
      spawnStdio->ChildStdIn[i],
      spawnStdio->ChildStdOut[i],
      spawnStdio->ChildStdErr,
    };
    this->Processes.emplace_back(
      this->SpawnProcess(builder, builder->Processes[i], stdio));
  }

  this->StdOutStream = std::move(spawnStdio->ParentStdOut);
  this->StdErrStream = std::move(spawnStdio->ParentStdErr);
  this->Valid = true;
}

std::optional<cmUVProcessChain::Impl::SpawnStdio>
cmUVProcessChain::Impl::MakeStdio(cmUVProcessChainBuilder const* builder,
                                  uv_loop_t* loop)
{
  SpawnStdio spawnStdio;
  spawnStdio.ChildStdIn.resize(builder->Processes.size());
  spawnStdio.ChildStdOut.resize(builder->Processes.size());

  uv_stdio_container_t& stdIn = spawnStdio.ChildStdIn.front();
  cmUVProcessChainBuilder::StdioConfiguration const& stdInConfig =
    builder->Stdio[cmUVProcessChainBuilder::Stream_INPUT];
  switch (stdInConfig.Type) {
    case cmUVProcessChainBuilder::None:
      stdIn.flags = UV_IGNORE;
      break;

    case cmUVProcessChainBuilder::Builtin: {
      // FIXME
      break;
    }

    case cmUVProcessChainBuilder::External:
      stdIn.flags = UV_INHERIT_FD;
      stdIn.data.fd = stdInConfig.FileDescriptor;
      break;
  }

  uv_stdio_container_t& stdOut = spawnStdio.ChildStdOut.back();
  cmUVProcessChainBuilder::StdioConfiguration const& stdOutConfig =
    builder->Stdio[cmUVProcessChainBuilder::Stream_OUTPUT];
  switch (stdOutConfig.Type) {
    case cmUVProcessChainBuilder::None:
      stdOut.flags = UV_IGNORE;
      break;

    case cmUVProcessChainBuilder::Builtin: {
      cm::UVPipe pipe = [builder, loop, &stdOut]() {
#if defined(_WIN32)
        if (builder->MergedBuiltinStreams) {
          // On Windows, using UV_INHERIT_STREAM with the same stream
          // multiple times causes libuv to create multiple inherited
          // duplicates, which can then leak into grandchildren.
          // Use UV_INHERIT_FD with the same file descriptor instead.
          cm::UVPipeFds pipeFds;
          stdOut.flags = UV_INHERIT_FD;
          stdOut.data.fd = pipeFds.Write();
          return cm::UVPipe(loop, std::move(pipeFds));
        }
#else
        static_cast<void>(builder);
#endif
        cm::UVPipe pipeOut(loop);
        stdOut.flags = UV_INHERIT_STREAM;
        stdOut.data.stream = pipeOut.Write;
        return pipeOut;
      }();
      if (pipe.Status != 0) {
        return std::nullopt;
      }
      spawnStdio.ParentStdOut = std::move(pipe.Read);
      spawnStdio.ChildPipes.emplace_back(std::move(pipe.Write));
    } break;

    case cmUVProcessChainBuilder::External:
      stdOut.flags = UV_INHERIT_FD;
      stdOut.data.fd = stdOutConfig.FileDescriptor;
      break;
  }

  uv_stdio_container_t& stdErr = spawnStdio.ChildStdErr;
  cmUVProcessChainBuilder::StdioConfiguration const& stdErrConfig =
    builder->Stdio[cmUVProcessChainBuilder::Stream_ERROR];
  switch (stdErrConfig.Type) {
    case cmUVProcessChainBuilder::None:
      stdErr.flags = UV_IGNORE;
      break;

    case cmUVProcessChainBuilder::Builtin: {
      if (builder->MergedBuiltinStreams) {
        stdErr = stdOut;
      } else {
        cm::UVPipe pipe(loop);
        if (pipe.Status != 0) {
          return std::nullopt;
        }
        stdErr.flags = UV_INHERIT_STREAM;
        stdErr.data.stream = pipe.Write;
        spawnStdio.ParentStdErr = std::move(pipe.Read);
        spawnStdio.ChildPipes.emplace_back(std::move(pipe.Write));
      }
    } break;

    case cmUVProcessChainBuilder::External:
      stdErr.flags = UV_INHERIT_FD;
      stdErr.data.fd = stdErrConfig.FileDescriptor;
      break;
  }

  for (std::size_t i = 1; i < builder->Processes.size(); ++i) {
    cm::UVPipe pipe(loop);
    if (pipe.Status != 0) {
      return std::nullopt;
    }
    spawnStdio.ChildStdOut[i - 1].flags = UV_INHERIT_STREAM;
    spawnStdio.ChildStdOut[i - 1].data.stream = pipe.Write;
    spawnStdio.ChildPipes.emplace_back(std::move(pipe.Write));
    spawnStdio.ChildStdIn[i].flags = UV_INHERIT_STREAM;
    spawnStdio.ChildStdIn[i].data.stream = pipe.Read;
    spawnStdio.ChildPipes.emplace_back(std::move(pipe.Read));
  }

  return std::make_optional<SpawnStdio>(std::move(spawnStdio));
}

std::unique_ptr<cmUVProcessChain::Impl::ProcessData>
cmUVProcessChain::Impl::SpawnProcess(
  cmUVProcessChainBuilder const* builder,
  cmUVProcessChainBuilder::ProcessConfiguration const& config,
  std::array<uv_stdio_container_t, 3> const& stdio)
{
  auto process = std::make_unique<ProcessData>(this);

  auto options = uv_process_options_t();

  // Bounds were checked at add time, first element is guaranteed to exist
  options.file = config.Arguments[0].c_str();

  std::vector<char const*> arguments;
  arguments.reserve(config.Arguments.size());
  for (auto const& arg : config.Arguments) {
    arguments.push_back(arg.c_str());
  }
  arguments.push_back(nullptr);
  options.args = const_cast<char**>(arguments.data());
  options.flags = UV_PROCESS_WINDOWS_HIDE;
  if (builder->Detached) {
    options.flags |= UV_PROCESS_DETACHED;
  }
#if UV_VERSION_MAJOR > 1 ||                                                   \
  (UV_VERSION_MAJOR == 1 && UV_VERSION_MINOR >= 48) ||                        \
  !defined(CMAKE_USE_SYSTEM_LIBUV)
  options.flags |= UV_PROCESS_WINDOWS_FILE_PATH_EXACT_NAME;
#endif
#if UV_VERSION_MAJOR > 1 || !defined(CMAKE_USE_SYSTEM_LIBUV)
  options.flags |= UV_PROCESS_WINDOWS_USE_PARENT_ERROR_MODE;
#endif
  if (!builder->WorkingDirectory.empty()) {
    options.cwd = builder->WorkingDirectory.c_str();
  }

  auto env = std::vector<char const*>{};
  if (!builder->Environment.empty()) {
    env.reserve(builder->Environment.size() + 1);
    for (auto const& var : builder->Environment) {
      env.push_back(var.c_str());
    }
    env.push_back(nullptr);
    options.env = const_cast<char**>(env.data());
  }

  options.stdio = const_cast<uv_stdio_container_t*>(stdio.data());
  options.stdio_count = static_cast<int>(stdio.size());
  options.exit_cb = [](uv_process_t* handle, int64_t exitStatus,
                       int termSignal) {
    auto* processData = static_cast<ProcessData*>(handle->data);
    processData->ProcessStatus.ExitStatus = exitStatus;
    processData->ProcessStatus.TermSignal = termSignal;
    processData->Finish();
  };

  if ((process->ProcessStatus.SpawnResult =
         process->Process.spawn(*this->Loop, options, process.get())) < 0) {
    process->Finish();
  }
#ifdef _WIN32
  else {
    // libuv may close its native handle before invoking the exit callback.
    // Retain our own handle so callers can query child resource usage after
    // the process exits.  Leave it null if duplication fails.
    HANDLE handle = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), process->Process->process_handle,
                        GetCurrentProcess(), &handle, 0, FALSE,
                        DUPLICATE_SAME_ACCESS)) {
      process->NativeProcessHandle = handle;
    }
  }
#endif
  if (builder->Detached) {
    uv_unref((uv_handle_t*)process->Process);
  }
  return process;
}

bool cmUVProcessChain::Impl::Wait(std::optional<cmDuration> waitTimeout)
{
  if (!this->Valid) {
    return true;
  }

  bool waitTimedOut = false;
  cm::uv_timer_ptr waitTimer;

  if (waitTimeout) {
    auto const msec =
      std::chrono::duration_cast<std::chrono::milliseconds>(*waitTimeout);
    waitTimer.init(*this->Loop, &waitTimedOut);
    waitTimer.start(
      [](uv_timer_t* handle) {
        auto* pWaitTimedOut = static_cast<bool*>(handle->data);
        *pWaitTimedOut = true;
      },
      static_cast<uint64_t>(msec.count()), 0, cm::uv_update_time::yes);
  }

  while (!waitTimedOut && this->ProcessesCompleted < this->Processes.size()) {
    uv_run(this->Loop, UV_RUN_ONCE);
  }

  return !waitTimedOut;
}

void cmUVProcessChain::Impl::Terminate()
{
  for (std::unique_ptr<ProcessData> const& p : this->Processes) {
    if (!p->ProcessStatus.Finished) {
      cmsysProcess_KillPID(static_cast<unsigned long>(p->Process->pid));
    }
  }
}

void cmUVProcessChain::Impl::ProcessData::Finish()
{
  this->ProcessStatus.Finished = true;
  this->Chain->ProcessesCompleted++;
}

cmUVProcessChain::cmUVProcessChain(cmUVProcessChainBuilder const* builder)
  : Impl_(std::make_unique<Impl>(builder))
{
}

cmUVProcessChain::cmUVProcessChain(cmUVProcessChain&& other) noexcept
  : Impl_(std::move(other.Impl_))
{
}

cmUVProcessChain::~cmUVProcessChain() = default;

cmUVProcessChain& cmUVProcessChain::operator=(
  cmUVProcessChain&& other) noexcept
{
  this->Impl_ = std::move(other.Impl_);
  return *this;
}

uv_loop_t& cmUVProcessChain::GetLoop()
{
  return *this->Impl_->Loop;
}

cm::uv_stream_ptr const& cmUVProcessChain::StdOutStream() const
{
  return this->Impl_->StdOutStream;
}

cm::uv_stream_ptr const& cmUVProcessChain::StdErrStream() const
{
  return this->Impl_->StdErrStream;
}

bool cmUVProcessChain::Valid() const
{
  return this->Impl_->Valid;
}

void cmUVProcessChain::Wait()
{
  this->Wait(std::nullopt);
}

bool cmUVProcessChain::Wait(std::optional<cmDuration> waitTimeout)
{
  return this->Impl_->Wait(waitTimeout);
}

std::vector<cmUVProcessChain::Status const*> cmUVProcessChain::GetStatus()
  const
{
  std::vector<cmUVProcessChain::Status const*> statuses(
    this->Impl_->Processes.size(), nullptr);
  for (std::size_t i = 0; i < statuses.size(); i++) {
    statuses[i] = &this->GetStatus(i);
  }
  return statuses;
}

cmUVProcessChain::Status const& cmUVProcessChain::GetStatus(
  std::size_t index) const
{
  return this->Impl_->Processes[index]->ProcessStatus;
}

bool cmUVProcessChain::Finished() const
{
  return this->Impl_->ProcessesCompleted >= this->Impl_->Processes.size();
}

void* cmUVProcessChain::GetNativeProcessHandle(std::size_t index) const
{
  if (index >= this->Impl_->Processes.size()) {
    return nullptr;
  }
#ifdef _WIN32
  return this->Impl_->Processes[index]->NativeProcessHandle;
#else
  static_cast<void>(index);
  return nullptr;
#endif
}

void cmUVProcessChain::Terminate()
{
  this->Impl_->Terminate();
}

std::pair<cmUVProcessChain::ExceptionCode, std::string>
cmUVProcessChain::Status::GetException() const
{
  if (this->SpawnResult) {
    return std::make_pair(ExceptionCode::Spawn,
                          uv_strerror(this->SpawnResult));
  }
#ifdef _WIN32
  if (this->Finished && (this->ExitStatus & 0xF0000000) == 0xC0000000) {
    // Child terminated due to exceptional behavior.
    switch (this->ExitStatus) {
      case STATUS_CONTROL_C_EXIT:
        return std::make_pair(ExceptionCode::Interrupt, "User interrupt");

      case STATUS_FLOAT_DENORMAL_OPERAND:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point exception (denormal operand)");
      case STATUS_FLOAT_DIVIDE_BY_ZERO:
        return std::make_pair(ExceptionCode::Numerical, "Divide-by-zero");
      case STATUS_FLOAT_INEXACT_RESULT:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point exception (inexact result)");
      case STATUS_FLOAT_INVALID_OPERATION:
        return std::make_pair(ExceptionCode::Numerical,
                              "Invalid floating-point operation");
      case STATUS_FLOAT_OVERFLOW:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point overflow");
      case STATUS_FLOAT_STACK_CHECK:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point stack check failed");
      case STATUS_FLOAT_UNDERFLOW:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point underflow");
#  ifdef STATUS_FLOAT_MULTIPLE_FAULTS
      case STATUS_FLOAT_MULTIPLE_FAULTS:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point exception (multiple faults)");
#  endif
#  ifdef STATUS_FLOAT_MULTIPLE_TRAPS
      case STATUS_FLOAT_MULTIPLE_TRAPS:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point exception (multiple traps)");
#  endif
      case STATUS_INTEGER_DIVIDE_BY_ZERO:
        return std::make_pair(ExceptionCode::Numerical,
                              "Integer divide-by-zero");
      case STATUS_INTEGER_OVERFLOW:
        return std::make_pair(ExceptionCode::Numerical, "Integer overflow");

      case STATUS_DATATYPE_MISALIGNMENT:
        return std::make_pair(ExceptionCode::Fault, "Datatype misalignment");
      case STATUS_ACCESS_VIOLATION:
        return std::make_pair(ExceptionCode::Fault, "Access violation");
      case STATUS_IN_PAGE_ERROR:
        return std::make_pair(ExceptionCode::Fault, "In-page error");
      case STATUS_INVALID_HANDLE:
        return std::make_pair(ExceptionCode::Fault, "Invalid handle");
      case STATUS_NONCONTINUABLE_EXCEPTION:
        return std::make_pair(ExceptionCode::Fault,
                              "Noncontinuable exception");
      case STATUS_INVALID_DISPOSITION:
        return std::make_pair(ExceptionCode::Fault, "Invalid disposition");
      case STATUS_ARRAY_BOUNDS_EXCEEDED:
        return std::make_pair(ExceptionCode::Fault, "Array bounds exceeded");
      case STATUS_STACK_OVERFLOW:
        return std::make_pair(ExceptionCode::Fault, "Stack overflow");

      case STATUS_ILLEGAL_INSTRUCTION:
        return std::make_pair(ExceptionCode::Illegal, "Illegal instruction");
      case STATUS_PRIVILEGED_INSTRUCTION:
        return std::make_pair(ExceptionCode::Illegal,
                              "Privileged instruction");

      case STATUS_NO_MEMORY:
      default: {
        char buf[256];
        snprintf(buf, sizeof(buf), "Exit code 0x%x",
                 static_cast<unsigned int>(this->ExitStatus));
        return std::make_pair(ExceptionCode::Other, buf);
      }
    }
  }
#else
  if (this->Finished && this->TermSignal) {
    switch (this->TermSignal) {
#  ifdef SIGSEGV
      case SIGSEGV:
        return std::make_pair(ExceptionCode::Fault, "Segmentation fault");
#  endif
#  ifdef SIGBUS
#    if !defined(SIGSEGV) || SIGBUS != SIGSEGV
      case SIGBUS:
        return std::make_pair(ExceptionCode::Fault, "Bus error");
#    endif
#  endif
#  ifdef SIGFPE
      case SIGFPE:
        return std::make_pair(ExceptionCode::Numerical,
                              "Floating-point exception");
#  endif
#  ifdef SIGILL
      case SIGILL:
        return std::make_pair(ExceptionCode::Illegal, "Illegal instruction");
#  endif
#  ifdef SIGINT
      case SIGINT:
        return std::make_pair(ExceptionCode::Interrupt, "User interrupt");
#  endif
#  ifdef SIGABRT
      case SIGABRT:
        return std::make_pair(ExceptionCode::Other, "Subprocess aborted");
#  endif
#  ifdef SIGKILL
      case SIGKILL:
        return std::make_pair(ExceptionCode::Other, "Subprocess killed");
#  endif
#  ifdef SIGTERM
      case SIGTERM:
        return std::make_pair(ExceptionCode::Other, "Subprocess terminated");
#  endif
#  ifdef SIGHUP
      case SIGHUP:
        return std::make_pair(ExceptionCode::Other, "SIGHUP");
#  endif
#  ifdef SIGQUIT
      case SIGQUIT:
        return std::make_pair(ExceptionCode::Other, "SIGQUIT");
#  endif
#  ifdef SIGTRAP
      case SIGTRAP:
        return std::make_pair(ExceptionCode::Other, "SIGTRAP");
#  endif
#  ifdef SIGIOT
#    if !defined(SIGABRT) || SIGIOT != SIGABRT
      case SIGIOT:
        return std::make_pair(ExceptionCode::Other, "SIGIOT");
#    endif
#  endif
#  ifdef SIGUSR1
      case SIGUSR1:
        return std::make_pair(ExceptionCode::Other, "SIGUSR1");
#  endif
#  ifdef SIGUSR2
      case SIGUSR2:
        return std::make_pair(ExceptionCode::Other, "SIGUSR2");
#  endif
#  ifdef SIGPIPE
      case SIGPIPE:
        return std::make_pair(ExceptionCode::Other, "SIGPIPE");
#  endif
#  ifdef SIGALRM
      case SIGALRM:
        return std::make_pair(ExceptionCode::Other, "SIGALRM");
#  endif
#  ifdef SIGSTKFLT
      case SIGSTKFLT:
        return std::make_pair(ExceptionCode::Other, "SIGSTKFLT");
#  endif
#  ifdef SIGCHLD
      case SIGCHLD:
        return std::make_pair(ExceptionCode::Other, "SIGCHLD");
#  elif defined(SIGCLD)
      case SIGCLD:
        return std::make_pair(ExceptionCode::Other, "SIGCLD");
#  endif
#  ifdef SIGCONT
      case SIGCONT:
        return std::make_pair(ExceptionCode::Other, "SIGCONT");
#  endif
#  ifdef SIGSTOP
      case SIGSTOP:
        return std::make_pair(ExceptionCode::Other, "SIGSTOP");
#  endif
#  ifdef SIGTSTP
      case SIGTSTP:
        return std::make_pair(ExceptionCode::Other, "SIGTSTP");
#  endif
#  ifdef SIGTTIN
      case SIGTTIN:
        return std::make_pair(ExceptionCode::Other, "SIGTTIN");
#  endif
#  ifdef SIGTTOU
      case SIGTTOU:
        return std::make_pair(ExceptionCode::Other, "SIGTTOU");
#  endif
#  ifdef SIGURG
      case SIGURG:
        return std::make_pair(ExceptionCode::Other, "SIGURG");
#  endif
#  ifdef SIGXCPU
      case SIGXCPU:
        return std::make_pair(ExceptionCode::Other, "SIGXCPU");
#  endif
#  ifdef SIGXFSZ
      case SIGXFSZ:
        return std::make_pair(ExceptionCode::Other, "SIGXFSZ");
#  endif
#  ifdef SIGVTALRM
      case SIGVTALRM:
        return std::make_pair(ExceptionCode::Other, "SIGVTALRM");
#  endif
#  ifdef SIGPROF
      case SIGPROF:
        return std::make_pair(ExceptionCode::Other, "SIGPROF");
#  endif
#  ifdef SIGWINCH
      case SIGWINCH:
        return std::make_pair(ExceptionCode::Other, "SIGWINCH");
#  endif
#  ifdef SIGPOLL
      case SIGPOLL:
        return std::make_pair(ExceptionCode::Other, "SIGPOLL");
#  endif
#  ifdef SIGIO
#    if !defined(SIGPOLL) || SIGIO != SIGPOLL
      case SIGIO:
        return std::make_pair(ExceptionCode::Other, "SIGIO");
#    endif
#  endif
#  ifdef SIGPWR
      case SIGPWR:
        return std::make_pair(ExceptionCode::Other, "SIGPWR");
#  endif
#  ifdef SIGSYS
      case SIGSYS:
        return std::make_pair(ExceptionCode::Other, "SIGSYS");
#  endif
#  ifdef SIGUNUSED
#    if !defined(SIGSYS) || SIGUNUSED != SIGSYS
      case SIGUNUSED:
        return std::make_pair(ExceptionCode::Other, "SIGUNUSED");
#    endif
#  endif
      default: {
        char buf[256];
        snprintf(buf, sizeof(buf), "Signal %d", this->TermSignal);
        return std::make_pair(ExceptionCode::Other, buf);
      }
    }
  }
#endif
  return std::make_pair(ExceptionCode::None, "");
}
