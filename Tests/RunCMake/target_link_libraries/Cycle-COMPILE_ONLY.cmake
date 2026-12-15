enable_language(C)

# FIXME(#27792): This non-STATIC_LIBRARY target ordering cycle
# is accidentally accepted because the `B: A` edge is missing.
# When the edge is added, perhaps by policy, we either need to
# reject the cycle or find another justification to accept it.
add_library(A SHARED empty.c)
add_library(B SHARED empty.c)
target_link_libraries(A PRIVATE B)
target_link_libraries(B PRIVATE $<COMPILE_ONLY:A>)
