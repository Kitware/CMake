/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmUVPipe.h"

#include <utility>

#if defined(_WIN32)
#  include <windows.h>

#  include <io.h>
#else
#  include <cerrno>

#  include <fcntl.h>
#  include <unistd.h>
#endif

#include <cm3p/uv.h>

namespace cm {

UVPipeFds::UVPipeFds() noexcept
{
#if defined(_WIN32)
  HANDLE readH;
  HANDLE writeH;
  SECURITY_ATTRIBUTES attr;
  attr.nLength = sizeof(attr);
  attr.lpSecurityDescriptor = nullptr;
  attr.bInheritHandle = FALSE;
  if (!CreatePipe(&readH, &writeH, &attr, 0)) {
    this->Status_ = uv_translate_sys_error(GetLastError());
  } else if ((this->Read_ = _open_osfhandle((intptr_t)readH, 0)) == -1) {
    this->Status_ = uv_translate_sys_error(GetLastError());
    CloseHandle(writeH);
    CloseHandle(readH);
  } else if ((this->Write_ = _open_osfhandle((intptr_t)writeH, 0)) == -1) {
    this->Status_ = uv_translate_sys_error(GetLastError());
    CloseHandle(writeH);
    close(this->TakeRead());
  } else {
    this->Status_ = 0;
  }
#else
  int fds[2];
  if (pipe(fds) == -1) {
    this->Status_ = uv_translate_sys_error(errno);
  } else if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) == -1 ||
             fcntl(fds[1], F_SETFD, FD_CLOEXEC) == -1) {
    this->Status_ = uv_translate_sys_error(errno);
    close(fds[0]);
    close(fds[1]);
  } else {
    this->Status_ = 0;
    this->Read_ = fds[0];
    this->Write_ = fds[1];
  }
#endif
}

UVPipeFds::~UVPipeFds() noexcept
{
  if (this->Read_ > 2) {
    close(this->Read_);
  }
  if (this->Write_ > 2) {
    close(this->Write_);
  }
}

UVPipeFds::UVPipeFds(UVPipeFds&& r) noexcept
  : Read_(r.TakeRead())
  , Write_(r.TakeWrite())
  , Status_(r.Status_)
{
}

UVPipeFds& UVPipeFds::operator=(UVPipeFds&& r) noexcept
{
  if (this != &r) {
    this->Read_ = r.TakeRead();
    this->Write_ = r.TakeWrite();
    this->Status_ = r.Status_;
  }
  return *this;
}

int UVPipeFds::TakeRead()
{
  int const readFd = this->Read_;
  this->Read_ = -1;
  return readFd;
}

int UVPipeFds::TakeWrite()
{
  int const writeFd = this->Write_;
  this->Write_ = -1;
  return writeFd;
}

UVPipe::UVPipe(uv_loop_t* loop, UVPipeFds fds)
{
  if ((this->Status = fds.Status()) != 0) {
    return;
  }

  uv_pipe_ptr pipeRead;
  if ((this->Status = pipeRead.init(*loop, 0)) != 0) {
    return;
  }

  uv_pipe_ptr pipeWrite;
  if ((this->Status = pipeWrite.init(*loop, 0)) != 0) {
    return;
  }

  if ((this->Status = uv_pipe_open(pipeRead, fds.Read())) != 0) {
    return;
  }
  fds.TakeRead();

  if ((this->Status = uv_pipe_open(pipeWrite, fds.Write())) != 0) {
    return;
  }
  fds.TakeWrite();

  this->Read = std::move(pipeRead);
  this->Write = std::move(pipeWrite);
}

}
