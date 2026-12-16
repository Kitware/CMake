include(FetchGitCommon.cmake)

# A plain local path has only the commit cloned too, rather than every
# object copied.
add_shallow_fetcher(local ${repoDir})

# A fetch refspec given with GIT_CONFIG asks for more than the commit, so
# the ordinary clone is made.
set(refspecConfig "remote.origin.fetch=+refs/heads/other:refs/vendor/other")
add_shallow_fetcher(refspec ${repoUrl}
  GIT_CONFIG ${refspecConfig}
)

# So does one in a file that GIT_CONFIG includes.
set(includedConfig ${CMAKE_CURRENT_BINARY_DIR}/included.gitconfig)
file(WRITE ${includedConfig} [=[
[remote "origin"]
  fetch = +refs/heads/other:refs/vendor/other
]=])
add_shallow_fetcher(included ${repoUrl}
  GIT_CONFIG "include.path=${includedConfig}"
)

# The TLS settings also apply to later fetches, so the clone of only the
# commit records them as the ordinary clone does.
set(CMAKE_TLS_VERSION 1.2)
set(CMAKE_TLS_VERIFY OFF)
add_shallow_fetcher(tls ${repoUrl})
add_shallow_fetcher(tls_refspec ${repoUrl}
  GIT_CONFIG ${refspecConfig}
)
unset(CMAKE_TLS_VERSION)
unset(CMAKE_TLS_VERIFY)

# The repository made for the commit must have the object format of the
# remote, even when the client's default format is different.
add_shallow_fetcher(sha256 file://${repos}/sha256.git)

# A commit the server doesn't have can't be cloned by itself, or with the
# branch tips and tags, so the checkout fails.
add_shallow_fetcher(missing ${repoUrl})
