#pragma once

template <typename T>
void pch_instantiate_fn();

struct PchForwardDecl;
inline void pch_instantiate_caller()
{
  pch_instantiate_fn<PchForwardDecl>();
}

template <typename T>
void pch_instantiate_fn()
{
  T t;
  (void)t;
}
