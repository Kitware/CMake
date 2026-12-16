include(FetchGitCommon.cmake)

# The server at repoUrl uses git protocol version 0 without
# allowReachableSHA1InWant, so it only sends the commits that its refs
# point at.

# A commit that only a tag points at.
add_shallow_fetcher(tagged ${repoUrl}
  GIT_CONFIG protocol.version=0
  GIT_PROGRESS ON
)

# A branch tip, to update to a commit that only a tag points at.
add_shallow_fetcher(tip ${repoUrl}
  GIT_CONFIG protocol.version=0
)

# A branch tip, to update to a commit that the branch has passed.
add_shallow_fetcher(advance ${repoUrl}
  GIT_CONFIG protocol.version=0
)
