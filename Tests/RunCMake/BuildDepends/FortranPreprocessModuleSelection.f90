#define CHOICE 2
#if CHOICE == 2
module actual
  use dependency, only: val
end module
#else
module unselected
end module
#endif
