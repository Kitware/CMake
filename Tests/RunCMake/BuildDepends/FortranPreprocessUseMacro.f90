program main
#define NEEDED dependency
  use NEEDED, only: val
  if (val == 42) stop 1
  stop 2
end
