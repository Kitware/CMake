/* Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
   file LICENSE.rst or https://cmake.org/licensing for details.  */
#include "cmGetPipes.h"

#include "cmUVPipe.h"

int cmGetPipes(int* fds)
{
  cm::UVPipeFds pipeFds;
  if (pipeFds.Status() == 0) {
    fds[0] = pipeFds.TakeRead();
    fds[1] = pipeFds.TakeWrite();
  }
  return pipeFds.Status();
}
