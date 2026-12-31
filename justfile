set shell := ["bash", "-euo", "pipefail", "-c"]

# Bare-metal labs: just baremetal <recipe>
mod baremetal 'labs/baremetal'

# U-Boot labs: just u-boot <recipe>
mod u-boot 'labs/u-boot'

# Kernel and root file system labs: just linux <recipe>
mod linux 'labs/linux'

# Driver labs: just drivers <recipe>
mod drivers 'labs/drivers'

# Debugging and tracing labs: just debug <recipe>
mod debug 'labs/debug'

# Talk to the real board: just board <recipe>
mod board

# List recipes, including those in modules
default:
    @just --list --list-submodules

# Install the git hooks defined in cog.toml
setup:
    cog install-hook --all --overwrite

# Install the extensions in .vscode/extensions.json into an existing VS Code profile
vscode profile=file_name(justfile_directory()):
    code --profile {{ quote(profile) }} $(jq -r '.recommendations[] | "--install-extension " + .' .vscode/extensions.json)

# Download the reference manuals into docs/vendor/downloads
refs:
    docs/fetch-references.sh

# Format all files
fmt:
    treefmt

# Fail if any file is not formatted
fmt-check:
    treefmt --ci

# Check spelling
typos:
    typos

# Lint shell scripts
lint:
    git ls-files -z '*.sh' | xargs -0 shellcheck

# Run every check that needs no board
check: fmt-check typos lint baremetal::check-all u-boot::check-all linux::check-all drivers::check-all debug::check-all

# Create a release commit, tag and changelog entry
release:
    cog bump --auto
