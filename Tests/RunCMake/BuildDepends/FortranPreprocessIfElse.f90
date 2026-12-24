module actual
#if 0
  use phantom
#else
  use dependency, only: val
#endif
end module
