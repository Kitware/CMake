/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#pragma once
#include "cmConfigure.h" // IWYU pragma: keep

namespace cm {

/** Create a pipe and own the file descriptors.  */
class UVPipeFds
{
  int Read_ = -1;
  int Write_ = -1;
  int Status_ = 0;

public:
  UVPipeFds() noexcept;
  ~UVPipeFds() noexcept;
  UVPipeFds(UVPipeFds&& r) noexcept;
  UVPipeFds(UVPipeFds const&) = delete;
  UVPipeFds& operator=(UVPipeFds&& r) noexcept;
  UVPipeFds& operator=(UVPipeFds const&) = delete;

  /** Get the libuv error status.  0 on success.  */
  int Status() const { return this->Status_; }

  int Read() const { return this->Read_; }
  int Write() const { return this->Write_; }

  /** Take ownership of the read descriptor and return it to the caller.  */
  int TakeRead();

  /** Take ownership of the write descriptor and return it to the caller.  */
  int TakeWrite();
};

}
