set shell := ["bash", "-euo", "pipefail", "-c"]

# List recipes, including those in modules
default:
    @just --list --list-submodules

# Install the git hooks defined in cog.toml
setup:
    cog install-hook --all --overwrite

# Format all files
fmt:
    treefmt

# Fail if any file is not formatted
fmt-check:
    treefmt --ci

# Check spelling
typos:
    typos

# Run every check that needs no board
check: fmt-check typos

# Create a release commit, tag and changelog entry
release:
    cog bump --auto
