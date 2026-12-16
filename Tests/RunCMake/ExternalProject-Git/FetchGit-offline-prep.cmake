# Take the remote away so that any fetch would fail.
file(RENAME ${repo} ${repo}-offline)
