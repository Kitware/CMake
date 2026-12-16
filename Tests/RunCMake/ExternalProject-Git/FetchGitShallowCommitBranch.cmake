include(FetchGitCommon.cmake)

# Clone an untagged commit in the middle of the history. A later update
# to a bare branch name leaves a local branch at the original pin.
add_shallow_fetcher(work file://${repos}/plain.git)

# Start with an ordinary shallow clone at a branch. Pinning the same
# commit, then switching to a tag or a different hash, keeps the clone.
add_shallow_fetcher(branch ${repoUrl})

# git clone records the remote's default branch as origin/HEAD. The first
# fetch of branches into a clone of only a commit does too, even when git
# fetch doesn't, as in older versions and with this setting.
add_shallow_fetcher(head ${repoUrl}
  GIT_CONFIG remote.origin.followRemoteHEAD=never
)

# An update to another commit fetches the tags that point at it too, and
# the clone still has no branches.
add_shallow_fetcher(tags ${repoUrl})

# A bare name means the remote's default branch even if a tag has that name
# too, as in an ordinary clone, which has a local branch of that name. The
# tag points at the pin here, so the clone has it. git must not need to
# guess the branch either.
add_shallow_fetcher(default file://${repos}/default-branch.git
  GIT_CONFIG checkout.guess=false
)
