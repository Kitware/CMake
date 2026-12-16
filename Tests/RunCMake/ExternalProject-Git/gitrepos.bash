#!/usr/bin/env bash

# Generates gitrepos.tgz, the sample repositories that the cases clone, and
# gitrepos.cmake, the hashes of their commits. The repositories keep their
# objects loose, which every version of git reads. The names and dates are
# fixed, so the hashes only change when the content below does.

set -e

tmpdir="$(mktemp -d)"
readonly tmpdir
trap 'rm -rf "$tmpdir"' EXIT

outdir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
readonly outdir
readonly repos="$tmpdir/repos"

export GIT_AUTHOR_NAME='testauthor'
export GIT_AUTHOR_EMAIL='testauthor@cmake.org'
export GIT_AUTHOR_DATE='1767225600 +0000'
export GIT_COMMITTER_NAME="$GIT_AUTHOR_NAME"
export GIT_COMMITTER_EMAIL="$GIT_AUTHOR_EMAIL"
export GIT_COMMITTER_DATE="$GIT_AUTHOR_DATE"
export GIT_CONFIG_NOSYSTEM=1
export GIT_CONFIG_GLOBAL="$tmpdir/.gitconfig"

mkdir "$repos"

# Create the commits for each object format in its own work tree.
start_work() {
  git init --quiet -b master --object-format="$1" "$tmpdir/$1"
  cd "$tmpdir/$1"
}

# Commits an empty file on top of the given parent, or as a root commit,
# and prints the hash of the commit.
commit_file() {
  # Bash may clear errexit inside a command substitution.
  set -e
  local name="$1"
  local parent="$2"

  if [ -n "$parent" ]; then
    git checkout --quiet --detach "$parent"
  fi
  mkdir -p "$(dirname "$name")"
  : >"$name"
  git add "$name"
  git commit --quiet -m "Add $name"
  git rev-parse HEAD
}

# Makes an annotated tag of a commit and prints the hash of the tag object.
tag_commit() {
  set -e
  git tag -a -m "Tag $1" "$1" "$2"
  git rev-parse "refs/tags/$1"
}

# Makes the bare sample repository <name>.git from the commits of the
# current one. The remaining arguments are <hash>:<ref> pairs to push.
# Config lines are read from stdin.
make_repo() {
  local repo="$repos/$1.git"
  local format
  format=$(git rev-parse --show-object-format)
  shift

  git init --quiet -b master --bare --template= --object-format="$format" "$repo"
  git push --quiet "$repo" "$@"
  {
    echo '[core]'
    if [ "$format" = sha256 ]; then
      echo '	repositoryformatversion = 1'
    else
      echo '	repositoryformatversion = 0'
    fi
    echo '	bare = true'
    if [ "$format" = sha256 ]; then
      echo '[extensions]'
      echo '	objectformat = sha256'
    fi
    cat
  } >"$repo/config"
}

# Let a server send commits that are not branch tips or tags, as git servers
# commonly do, even to clients using git protocol version 0.
readonly lenient='[uploadpack]
	allowReachableSHA1InWant = true'
readonly strict='[uploadpack]
	allowReachableSHA1InWant = false'

start_work sha1

# Three commits in a line, which most of the repositories have, with two
# more for a branch to advance to, and one for another branch.
first=$(commit_file docs/firstFile.txt)
second=$(commit_file secondFile.txt)
third=$(commit_file thirdFile.txt)
fourth=$(commit_file fourthFile.txt)
fifth=$(commit_file fifthFile.txt)
other=$(commit_file otherFile.txt "$first")

# plain.git has a branch and no tags.
make_repo plain "$third:refs/heads/master" <<<"$lenient"

# refs.git has one commit, for FetchGitRefs to fetch tags of other commits
# into from main.git.
make_repo refs "$first:refs/heads/master" </dev/null

# main.git has two branches. Two annotated tags, one of them named like a
# branch, point at a commit that is not a branch tip, and a lightweight tag
# points at a branch tip. No ref points at the first commit, so a shallow
# clone has it only after asking for it by its hash.
annotated_tag=$(tag_commit annotated_tag "$second")
other_tag=$(tag_commit other "$second")
common_refs=(
  "$third:refs/heads/master"
  "$other:refs/heads/other"
  "$annotated_tag:refs/tags/annotated_tag"
  "$other_tag:refs/tags/other"
)

# Leave an unreferenced annotated tag object for FetchGitRefs.
check_for_hash=$(tag_commit check_for_hash "$other")
make_repo main "${common_refs[@]}" \
  "$other:refs/tags/lightweight_tag" \
  "$check_for_hash:refs/tags/check_for_hash" <<<"$lenient"
git -C "$repos/main.git" update-ref -d refs/tags/check_for_hash

# strict.git only sends the commits that its refs point at. Leave two
# more commits for FetchGitShallowCommitStrict to move master to.
make_repo strict "${common_refs[@]}" "$fifth:refs/heads/later" <<<"$strict"
git -C "$repos/strict.git" update-ref -d refs/heads/later

# taghash.git names its default branch and a tag after the hash of the first
# commit, both at the third. An annotated tag points at the second.
annotated=$(tag_commit annotated "$second")
make_repo taghash \
  "$third:refs/heads/$first" \
  "$third:refs/tags/$first" \
  "$annotated:refs/tags/annotated" <<<"$lenient"
echo "ref: refs/heads/$first" >"$repos/taghash.git/HEAD"

# default-branch.git has a tag named like its default branch, on a commit
# that is not the tip of the branch.
default_pin=$(git commit-tree -m 'Add pinned.txt' "$first^{tree}")
default_tip=$(
  git commit-tree -m 'Add later.txt' -p "$default_pin" "$second^{tree}"
)
make_repo default-branch \
  "$default_tip:refs/heads/master" \
  "$default_pin:refs/tags/master" <<<"$lenient"

# super.git has plain.git as the submodule "dep", then updates it, then
# removes .gitmodules but not the submodule.
git checkout --quiet --orphan super
git rm --quiet -r --cached .
printf '[submodule "dep"]\n\tpath = dep\n\turl = ../plain.git\n' >.gitmodules
git add .gitmodules
git update-index --add --cacheinfo "160000,$first,dep"
git commit --quiet -m 'Add submodule'
super_first=$(git rev-parse HEAD)
git update-index --cacheinfo "160000,$second,dep"
git commit --quiet -m 'Update submodule'
super_second=$(git rev-parse HEAD)
git rm --quiet .gitmodules
git commit --quiet -m 'Remove .gitmodules'
super_no_modules=$(git rev-parse HEAD)
make_repo super "$super_no_modules:refs/heads/master" </dev/null

# sha256.git has two commits in a line.
start_work sha256
first256=$(commit_file docs/firstFile.txt)
second256=$(commit_file secondFile.txt)
make_repo sha256 "$second256:refs/heads/master" <<<"$lenient"

cat >"$outdir/gitrepos.cmake" <<EOF
# Generated by gitrepos.bash, with the repositories in gitrepos.tgz.

# In plain.git, main.git, strict.git and taghash.git.
set(firstCommit $first)
set(secondCommit $second)
set(thirdCommit $third)
set(fourthCommit $fourth)
set(fifthCommit $fifth)
set(otherCommit $other)

# In main.git, an annotated tag object for otherCommit with no ref to it.
set(checkForHashTagObject $check_for_hash)

# In taghash.git, the annotated tag object.
set(annotatedTagObject $annotated)

# In default-branch.git.
set(defaultBranchPin $default_pin)
set(defaultBranchTip $default_tip)

# In super.git.
set(superFirst $super_first)
set(superSecond $super_second)
set(superNoModules $super_no_modules)

# In sha256.git.
set(firstCommit256 $first256)
set(secondCommit256 $second256)
EOF

if [ -n "$(find "$repos" -name '*.pack')" ]; then
  echo 'A repository has a pack file' >&2
  exit 1
fi

cd "$repos"
# Keep macOS metadata out of the sample repositories.
cmake -E tar czf "$outdir/gitrepos.tgz" --format=gnutar \
  --mtime='2026-01-01 00:00:00 UTC' -- *.git
